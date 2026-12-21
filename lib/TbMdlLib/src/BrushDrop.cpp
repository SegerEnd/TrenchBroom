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


#include "mdl/BrushDrop.h"

#include "mdl/Brush.h"

#include "kd/ranges/to.h"
#include "kd/ranges/zip_transform_view.h"
#include "kd/ranges/zip_view.h"

#include "vm/mat_ext.h"
#include "vm/quat.h"

#include <algorithm>
#include <mutex>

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
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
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

/** The shape of the brush, relative to the center of its bounds. */
JPH::ShapeRefC createShape(const Brush& brush)
{
  const auto center = brush.bounds().center();
  auto points = JPH::Array<JPH::Vec3>{};
  for (const auto& position : brush.vertexPositions())
  {
    points.push_back(toJolt(position - center));
  }

  // Jolt rejects slivers, so treat them like a tiny ball
  const auto hull = JPH::ConvexHullShapeSettings{points, Tolerance}.Create();
  return hull.IsValid() ? hull.Get() : new JPH::SphereShape{1.0f / float(UnitsPerMeter)};
}

JPH::BodyCreationSettings createBody(const Brush& brush, const bool moving)
{
  auto body = JPH::BodyCreationSettings{
    createShape(brush),
    toJolt(brush.bounds().center()),
    JPH::Quat::sIdentity(),
    moving ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
    moving ? MovingLayer : StaticLayer};
  body.mFriction = 0.7f;
  body.mRestitution = 0.05f;
  body.mMotionQuality = JPH::EMotionQuality::LinearCast; // don't fall through thin floors
  return body;
}

} // namespace

std::vector<DropFrame> dropBrushes(
  const std::vector<const Brush*>& brushes,
  const std::vector<const Brush*>& obstacles,
  const vm::bbox3d& worldBounds,
  const vm::vec3d& pushOrigin,
  const double pushSpeed)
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

  const auto maxContacts = JPH::uint(1024 + brushes.size() * 64);
  auto system = JPH::PhysicsSystem{};
  system.Init(
    JPH::uint(brushes.size() + obstacles.size()),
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
  for (const auto* obstacle : obstacles)
  {
    bodies.CreateAndAddBody(createBody(*obstacle, false), JPH::EActivation::DontActivate);
  }

  auto bodyIds = std::vector<JPH::BodyID>{};
  for (const auto* brush : brushes)
  {
    auto body = createBody(*brush, true);
    const auto offset = brush->bounds().center() - pushOrigin;
    body.mLinearVelocity = toJolt(
      vm::is_zero(offset, vm::Cd::almost_zero()) ? vm::vec3d{0, 0, 0}
                                                 : vm::normalize(offset) * pushSpeed);
    bodyIds.push_back(bodies.CreateAndAddBody(body, JPH::EActivation::Activate));
  }
  system.OptimizeBroadPhase();

  const auto currentFrame = [&]() {
    return kdl::views::zip_transform(
             [&](const auto* brush, const auto& bodyId) {
               auto position = JPH::RVec3{};
               auto rotation = JPH::Quat{};
               bodies.GetPositionAndRotation(bodyId, position, rotation);
               return vm::translation_matrix(fromJolt(position))
                      * vm::rotation_matrix(vm::quatd{
                        rotation.GetW(),
                        {rotation.GetX(), rotation.GetY(), rotation.GetZ()}})
                      * vm::translation_matrix(-brush->bounds().center());
             },
             brushes,
             bodyIds)
           | kdl::ranges::to<std::vector>();
  };

  const auto isInWorld = [&](const auto& frame) {
    return std::ranges::all_of(
      kdl::views::zip(brushes, frame), [&](const auto& brushAndTransform) {
        const auto& [brush, transform] = brushAndTransform;
        return worldBounds.contains(brush->bounds().transform(transform));
      });
  };

  auto allocator = JPH::TempAllocatorMalloc{};
  auto jobs = JPH::JobSystemThreadPool{JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers};

  auto frames = std::vector<DropFrame>{};
  frames.emplace_back(brushes.size(), vm::mat4x4d::identity());
  while (frames.size() < MaxFrames
         && system.GetNumActiveBodies(JPH::EBodyType::RigidBody) > 0)
  {
    system.Update(1.0f / float(DropFramesPerSecond), 2, &allocator, &jobs);
    auto frame = currentFrame();
    if (!isInWorld(frame))
    {
      break;
    }
    frames.push_back(std::move(frame));
  }
  return frames;
}

} // namespace tb::mdl
