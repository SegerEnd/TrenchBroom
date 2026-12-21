/*
 Copyright (C) 2026 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */


#include "mdl/ObjectDrop.h"

#include "kd/ranges/to.h"

#include "vm/mat_ext.h"
#include "vm/quat.h"

#include <mutex>
#include <ranges>

// Jolt requires this header to come first
#include <Jolt/Jolt.h>
// Keep this comment to prevent clang-format from sorting the other headers above it
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

namespace tb::mdl
{
namespace
{

constexpr auto MaxFrames = size_t{10 * DropFramesPerSecond};
constexpr auto Gravity = 800.0;

// Jolt expects lengths in meters
constexpr auto UnitsPerMeter = 32.0;

// How far bodies may overlap or keep apart, in meters
constexpr auto Tolerance = 0.0005f;

constexpr auto Friction = 0.7f;

// In kilograms per cubic meter, and in kilograms
constexpr auto Density = 1000.0f;
constexpr auto MinimumMass = 0.001f;

constexpr auto StaticLayer = JPH::ObjectLayer{0};
constexpr auto MovingLayer = JPH::ObjectLayer{1};
constexpr auto LayerCount = 2u;

JPH::Vec3 toJolt(const vm::vec3d& v)
{
  const auto meters = vm::vec3f{v / UnitsPerMeter};
  return {meters.x(), meters.y(), meters.z()};
}

vm::vec3d fromJolt(const JPH::Vec3& v)
{
  return vm::vec3d{v.GetX(), v.GetY(), v.GetZ()} * UnitsPerMeter;
}

void initializeJolt()
{
  static auto once = std::once_flag{};
  std::call_once(once, [] {
    JPH::RegisterDefaultAllocator();
    JPH::Factory::sInstance = new JPH::Factory{};
    JPH::RegisterTypes();
  });
}

JPH::ShapeRefC createPart(const std::vector<vm::vec3d>& corners, const vm::vec3d& center)
{
  auto points = JPH::Array<JPH::Vec3>{};
  for (const auto& corner : corners)
  {
    points.push_back(toJolt(corner - center));
  }

  // Jolt rejects slivers, so treat them like a tiny ball
  const auto hull = JPH::ConvexHullShapeSettings{points, Tolerance}.Create();
  return hull.IsValid() ? hull.Get() : new JPH::SphereShape{1.0f / float(UnitsPerMeter)};
}

/** A thin surface that stops objects from both sides. */
JPH::ShapeRefC createSurface(const std::vector<vm::vec3d>& triangles)
{
  auto joltTriangles = JPH::TriangleList{};
  for (size_t i = 0; i + 2 < triangles.size(); i += 3)
  {
    const auto a = toJolt(triangles[i]);
    const auto b = toJolt(triangles[i + 1]);
    const auto c = toJolt(triangles[i + 2]);
    joltTriangles.emplace_back(a, b, c);
    joltTriangles.emplace_back(a, c, b);
  }

  const auto surface = JPH::MeshShapeSettings{joltTriangles}.Create();
  return surface.IsValid() ? surface.Get() : nullptr;
}

JPH::BodyCreationSettings createObstacle(
  const JPH::Shape* shape, const vm::vec3d& position = vm::vec3d{0, 0, 0})
{
  auto body = JPH::BodyCreationSettings{
    shape,
    toJolt(position),
    JPH::Quat::sIdentity(),
    JPH::EMotionType::Static,
    StaticLayer};
  body.mFriction = Friction;
  return body;
}

vm::bbox3d objectBounds(const DropObject& object)
{
  return *vm::bbox3d::build(object.parts | std::views::join);
}

JPH::BodyCreationSettings createObject(const DropObject& object)
{
  const auto center = objectBounds(object).center();
  auto shape = JPH::StaticCompoundShapeSettings{};
  for (const auto& part : object.parts)
  {
    shape.AddShape(
      JPH::Vec3::sZero(), JPH::Quat::sIdentity(), createPart(part, center).GetPtr());
  }

  auto body = JPH::BodyCreationSettings{
    shape.Create().Get(),
    toJolt(center),
    JPH::Quat::sIdentity(),
    JPH::EMotionType::Dynamic,
    MovingLayer};
  body.mFriction = Friction;
  body.mMotionQuality = JPH::EMotionQuality::LinearCast; // don't fall through thin floors
  if (!object.canRotate)
  {
    body.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationY
                        | JPH::EAllowedDOFs::TranslationZ;
  }
  body.mLinearVelocity = toJolt(object.velocity);

  if (body.GetMassProperties().mMass < MinimumMass)
  {
    // flat objects have no volume, so weigh them as if they were one unit thick
    body.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
    body.mMassPropertiesOverride.SetMassAndInertiaOfSolidBox(
      JPH::Vec3::sMax(
        body.GetShape()->GetLocalBounds().GetSize(),
        JPH::Vec3::sReplicate(1.0f / float(UnitsPerMeter))),
      Density);
  }
  return body;
}

} // namespace

std::vector<DropFrame> dropObjects(
  const std::vector<DropObject>& objects,
  const DropObstacles& obstacles,
  const vm::bbox3d& worldBounds)
{
  initializeJolt();

  auto broadPhaseLayers = JPH::BroadPhaseLayerInterfaceTable{LayerCount, LayerCount};
  broadPhaseLayers.MapObjectToBroadPhaseLayer(StaticLayer, JPH::BroadPhaseLayer{0});
  broadPhaseLayers.MapObjectToBroadPhaseLayer(MovingLayer, JPH::BroadPhaseLayer{1});
  auto layerPairs = JPH::ObjectLayerPairFilterTable{LayerCount};
  layerPairs.EnableCollision(StaticLayer, MovingLayer);
  layerPairs.EnableCollision(MovingLayer, MovingLayer);
  const auto layerFilter = JPH::ObjectVsBroadPhaseLayerFilterTable{
    broadPhaseLayers, LayerCount, layerPairs, LayerCount};

  const auto maxContacts = JPH::uint(1024 + objects.size() * 64);
  auto system = JPH::PhysicsSystem{};
  system.Init(
    JPH::uint(objects.size() + obstacles.parts.size() + 1),
    0,
    maxContacts,
    maxContacts,
    broadPhaseLayers,
    layerFilter,
    layerPairs);
  system.SetGravity(toJolt({0, 0, -Gravity}));
  auto settings = system.GetPhysicsSettings();
  // These make piles of rubble come to rest without overlapping much
  settings.mPenetrationSlop = Tolerance;
  settings.mNumPositionSteps = 6;
  settings.mPointVelocitySleepThreshold = 0.1f;
  system.SetPhysicsSettings(settings);

  auto& bodies = system.GetBodyInterface();
  for (const auto& part : obstacles.parts)
  {
    const auto center = vm::bbox3d::build(part)->center();
    bodies.CreateAndAddBody(
      createObstacle(createPart(part, center), center), JPH::EActivation::DontActivate);
  }
  if (const auto surface = createSurface(obstacles.triangles))
  {
    bodies.CreateAndAddBody(createObstacle(surface), JPH::EActivation::DontActivate);
  }

  auto bodyIds = std::vector<JPH::BodyID>{};
  for (const auto& object : objects)
  {
    bodyIds.push_back(
      bodies.CreateAndAddBody(createObject(object), JPH::EActivation::Activate));
  }
  system.OptimizeBroadPhase();

  const auto bounds =
    objects | std::views::transform(objectBounds) | kdl::ranges::to<std::vector>();

  const auto currentTransform = [&](const size_t i) {
    auto position = JPH::RVec3{};
    auto rotation = JPH::Quat{};
    bodies.GetPositionAndRotation(bodyIds[i], position, rotation);
    return vm::translation_matrix(fromJolt(position))
           * vm::rotation_matrix(vm::quatd{
             rotation.GetW(), {rotation.GetX(), rotation.GetY(), rotation.GetZ()}})
           * vm::translation_matrix(-bounds[i].center());
  };

  auto allocator = JPH::TempAllocatorMalloc{};
  auto jobs = JPH::JobSystemThreadPool{JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers};

  auto frames = std::vector<DropFrame>{};
  frames.emplace_back(objects.size(), vm::mat4x4d::identity());
  while (frames.size() < MaxFrames
         && system.GetNumActiveBodies(JPH::EBodyType::RigidBody) > 0)
  {
    system.Update(1.0f / float(DropFramesPerSecond), 2, &allocator, &jobs);

    auto& frame = frames.emplace_back();
    for (size_t i = 0; i < objects.size(); ++i)
    {
      const auto transform = currentTransform(i);
      const auto isInWorld = worldBounds.contains(bounds[i].transform(transform));
      if (!isInWorld && bodies.IsAdded(bodyIds[i]))
      {
        bodies.RemoveBody(bodyIds[i]);
      }
      frame.push_back(isInWorld ? transform : vm::mat4x4d::identity());
    }
  }
  return frames;
}

} // namespace tb::mdl
