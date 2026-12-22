/*
 Copyright (C) 2010 Kristian Duske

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

#include "mdl/Brush.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/CatchConfig.h"
#include "mdl/MapFormat.h"
#include "mdl/Matchers.h"
#include "mdl/Polyhedron3.h"

#include "kd/ranges/contains.h"
#include "kd/ranges/fold.h"
#include "kd/ranges/to.h"
#include "kd/result.h"

#include "vm/approx.h"
#include "vm/constants.h"
#include "vm/ray.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <tuple>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_contains.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>

namespace tb::mdl
{
namespace
{

auto makeFace(const std::tuple<vm::vec3d, vm::vec3d, vm::vec3d>& face)
{
  return BrushFace::create(
           std::get<0>(face),
           std::get<1>(face),
           std::get<2>(face),
           "someName",
           UvAttributes{},
           SurfaceAttributes{},
           MapFormat::Standard)
         | kdl::value();
};

auto makeBrush(const std::vector<std::tuple<vm::vec3d, vm::vec3d, vm::vec3d>>& faces)
{
  return Brush::create(
           vm::bbox3d{8192.0},
           faces | std::views::transform(makeFace) | kdl::ranges::to<std::vector>())
         | kdl::value();
};

auto getMergedBounds(const std::vector<Brush>& brushes)
{
  return kdl::ranges::fold_left_first(
    brushes | std::views::transform([](const auto& brush) { return brush.bounds(); }),
    [](const auto& lhs, const auto& rhs) { return vm::merge(lhs, rhs); });
}

} // namespace

TEST_CASE("BrushBuilder")
{
  using Catch::Matchers::Contains;
  using Catch::Matchers::RangeEquals;

  const auto worldBounds = vm::bbox3d{8192.0};
  const auto vertexEpsilon = vm::Cd::almost_zero();

  SECTION("createCube")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    builder.createCube(128.0, "someName") | kdl::transform([](const auto& cube) {
      CHECK(cube.fullySpecified());
      CHECK(cube.bounds() == vm::bbox3d{-64.0, +64.0});

      CHECK_THAT(
        cube.faces()
          | std::views::transform([](const auto& face) { return face.materialName(); }),
        RangeEquals(std::vector<std::string>{6u, "someName"}));
    }) | kdl::transform_error([](const auto& e) { FAIL(e); });
  }

  SECTION("createCubeDefaults")
  {
    const auto defaultUvAttributes = UvAttributes{
      .offset = {0.5f, 0.5f},
      .scale = {0.5f, 0.5f},
      .rotation = 45.0f,
    };
    const auto defaultSurfaceAttributes = SurfaceAttributes{
      .contents = 1,
      .flags = 2,
      .value = 0.1f,
      .color = RgbB{255, 255, 255},
    };

    auto builder = BrushBuilder{
      MapFormat::Standard, worldBounds, defaultUvAttributes, defaultSurfaceAttributes};

    builder.createCube(128.0, "someName") | kdl::transform([&](const auto& cube) {
      CHECK(cube.fullySpecified());
      CHECK(cube.bounds() == vm::bbox3d{-64.0, +64.0});

      CHECK_THAT(
        cube.faces()
          | std::views::transform([](const auto& face) { return face.materialName(); }),
        RangeEquals(std::vector<std::string>{6u, "someName"}));
      CHECK_THAT(
        cube.faces()
          | std::views::transform([](const auto& face) { return face.uvAttributes(); }),
        RangeEquals(std::vector{6u, defaultUvAttributes}));
      CHECK_THAT(
        cube.faces() | std::views::transform([](const auto& face) {
          return face.surfaceAttributes();
        }),
        RangeEquals(std::vector{6u, defaultSurfaceAttributes}));
    }) | kdl::transform_error([](const auto& e) { FAIL(e); });
  }

  SECTION("createBrushDefaults")
  {
    const auto defaultUvAttributes = UvAttributes{
      .offset = {0.5f, 0.5f},
      .scale = {0.5f, 0.5f},
      .rotation = 45.0f,
    };
    const auto defaultSurfaceAttributes = SurfaceAttributes{
      .contents = 1,
      .flags = 2,
      .value = 0.1f,
      .color = RgbB{255, 255, 255},
    };

    auto builder = BrushBuilder{
      MapFormat::Standard, worldBounds, defaultUvAttributes, defaultSurfaceAttributes};

    builder.createBrush(
      Polyhedron3{
        vm::vec3d{-64, -64, -64},
        vm::vec3d{-64, -64, +64},
        vm::vec3d{-64, +64, -64},
        vm::vec3d{-64, +64, +64},
        vm::vec3d{+64, -64, -64},
        vm::vec3d{+64, -64, +64},
        vm::vec3d{+64, +64, -64},
        vm::vec3d{+64, +64, +64},
      },
      "someName")
      | kdl::transform([&](const auto& brush) {
          CHECK(brush.fullySpecified());
          CHECK(brush.bounds() == vm::bbox3d{-64.0, +64.0});

          CHECK_THAT(
            brush.faces() | std::views::transform([](const auto& face) {
              return face.materialName();
            }),
            RangeEquals(std::vector<std::string>{6u, "someName"}));
          CHECK_THAT(
            brush.faces() | std::views::transform([](const auto& face) {
              return face.uvAttributes();
            }),
            RangeEquals(std::vector{6u, defaultUvAttributes}));
          CHECK_THAT(
            brush.faces() | std::views::transform([](const auto& face) {
              return face.surfaceAttributes();
            }),
            RangeEquals(std::vector{6u, defaultSurfaceAttributes}));
        })
      | kdl::transform_error([](const auto& e) { FAIL(e); });
  }

  SECTION("createCylinder")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("Edge aligned cylinder")
    {
      builder.createCylinder(
        vm::bbox3d{{-32, -32, -32}, {32, 32, 32}},
        EdgeAlignedCircle{4},
        vm::axis::z,
        "someName")
        | kdl::transform([](const auto& cylinder) {
            CHECK(cylinder.bounds() == vm::bbox3d{{-32, -32, -32}, {32, 32, 32}});

            CHECK(
              cylinder
              == makeBrush({
                {{-32, -32, 32}, {-32, 32, -32}, {-32, 32, 32}},
                {{32, -32, 32}, {-32, -32, -32}, {-32, -32, 32}},
                {{32, 32, -32}, {-32, -32, -32}, {32, -32, -32}},
                {{32, 32, 32}, {-32, -32, 32}, {-32, 32, 32}},
                {{32, 32, 32}, {-32, 32, -32}, {32, 32, -32}},
                {{32, 32, 32}, {32, -32, -32}, {32, -32, 32}},
              }));
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("Scalable Cylinder")
    {
      SECTION("In square bounds")
      {
        builder.createCylinder(
          vm::bbox3d{{-32, -32, -32}, {32, 32, 32}},
          ScalableCircle{0},
          vm::axis::z,
          "someName")
          | kdl::transform([](const auto& cylinder) {
              CHECK(cylinder.bounds() == vm::bbox3d{{-32, -32, -32}, {32, 32, 32}});

              CHECK(
                cylinder
                == makeBrush({
                  {{-32, -8, 32}, {-32, 8, -32}, {-32, 8, 32}},
                  {{-24, -24, 32}, {-32, -8, -32}, {-32, -8, 32}},
                  {{-24, 24, 32}, {-32, 8, -32}, {-24, 24, -32}},
                  {{-8, -32, 32}, {-24, -24, -32}, {-24, -24, 32}},
                  {{-8, 32, 32}, {-24, 24, -32}, {-8, 32, -32}},
                  {{8, -32, 32}, {-8, -32, -32}, {-8, -32, 32}},
                  {{32, 8, -32}, {24, -24, -32}, {32, -8, -32}},
                  {{32, 8, 32}, {8, 32, 32}, {24, 24, 32}},
                  {{8, 32, 32}, {-8, 32, -32}, {8, 32, -32}},
                  {{24, -24, 32}, {8, -32, -32}, {8, -32, 32}},
                  {{24, 24, 32}, {8, 32, -32}, {24, 24, -32}},
                  {{32, -8, 32}, {24, -24, -32}, {24, -24, 32}},
                  {{32, 8, 32}, {24, 24, -32}, {32, 8, -32}},
                  {{32, 8, 32}, {32, -8, -32}, {32, -8, 32}},
                }));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }

      SECTION("In rectangular bounds")
      {
        builder.createCylinder(
          vm::bbox3d{{-64, -32, -32}, {64, 32, 32}},
          ScalableCircle{0},
          vm::axis::z,
          "someName")
          | kdl::transform([](const auto& cylinder) {
              CHECK(cylinder.bounds() == vm::bbox3d{{-64, -32, -32}, {64, 32, 32}});

              CHECK(
                cylinder
                == makeBrush({
                  {{-64, -8, 32}, {-64, 8, -32}, {-64, 8, 32}},
                  {{-56, -24, 32}, {-64, -8, -32}, {-64, -8, 32}},
                  {{-56, 24, 32}, {-64, 8, -32}, {-56, 24, -32}},
                  {{-40, -32, 32}, {-56, -24, -32}, {-56, -24, 32}},
                  {{-40, 32, 32}, {-56, 24, -32}, {-40, 32, -32}},
                  {{40, -32, 32}, {-40, -32, -32}, {-40, -32, 32}},
                  {{64, 8, -32}, {56, -24, -32}, {64, -8, -32}},
                  {{64, 8, 32}, {40, 32, 32}, {56, 24, 32}},
                  {{40, 32, 32}, {-40, 32, -32}, {40, 32, -32}},
                  {{56, -24, 32}, {40, -32, -32}, {40, -32, 32}},
                  {{56, 24, 32}, {40, 32, -32}, {56, 24, -32}},
                  {{64, -8, 32}, {56, -24, -32}, {56, -24, 32}},
                  {{64, 8, 32}, {56, 24, -32}, {64, 8, -32}},
                  {{64, 8, 32}, {64, -8, -32}, {64, -8, 32}},
                }));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }
    }
  }

  SECTION("createHollowCylinder")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    const auto bounds = vm::bbox3d{{-32, -32, -32}, {32, 32, 32}};
    builder.createHollowCylinder(
      bounds, 8.0, EdgeAlignedCircle{8}, vm::axis::z, "someName")
      | kdl::transform([&](const auto& brushes) {
          REQUIRE(brushes.size() == 8u);
          CHECK(getMergedBounds(brushes) == bounds);

          // Check only one brush to avoid clutter.
          const auto outerOffset = 13.254833995939043;
          const auto innerMin = -9.9411254969542853;
          const auto innerMax = 9.9411254969542835;
          const auto expectedBrush = makeBrush({
            {{24, innerMin, 32}, {24, innerMax, -32}, {24, innerMax, 32}},
            {{24, innerMax, -32}, {32, outerOffset, 32}, {24, innerMax, 32}},
            {{32, -outerOffset, 32}, {24, innerMin, -32}, {24, innerMin, 32}},
            {{32, outerOffset, -32}, {24, innerMin, -32}, {32, -outerOffset, -32}},
            {{32, outerOffset, 32}, {24, innerMin, 32}, {24, innerMax, 32}},
            {{32, outerOffset, 32}, {32, -outerOffset, -32}, {32, -outerOffset, 32}},
          });

          CHECK_THAT(
            brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
        })
      | kdl::transform_error([](const auto& e) { FAIL(e); });
  }

  SECTION("createArch")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("Arch with different circle modes")
    {
      const auto bounds = vm::bbox3d{{-128, -64, 0}, {128, 64, 64}};

      SECTION("Edge aligned")
      {
        builder.createArch(bounds, 16.0, EdgeAlignedCircle{16}, vm::axis::y, "someName")
          | kdl::transform([&](const auto& brushes) {
              REQUIRE(brushes.size() == 9u);
              CHECK(getMergedBounds(brushes) == bounds);

              // Check only one brush to avoid clutter.
              const auto expectedBrush = makeBrush({
                {{112, -64, 6.9638421181958083},
                 {112, 64, 0},
                 {112, 64, 6.9638421181958083}},
                {{128, 64, 12.730391512298111},
                 {112, -64, 6.9638421181958083},
                 {112, 64, 6.9638421181958083}},
                {{128, -64, 12.730391512298111},
                 {112, -64, 0},
                 {112, -64, 6.9638421181958083}},
                {{128, 64, 0}, {112, -64, 0}, {128, -64, 0}},
                {{128, 64, 12.730391512298111}, {112, 64, 0}, {128, 64, 0}},
                {{128, 64, 12.730391512298111},
                 {128, -64, 0},
                 {128, -64, 12.730391512298111}},
              });

              CHECK_THAT(
                brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }

      SECTION("Vertex aligned")
      {
        builder.createArch(bounds, 16.0, VertexAlignedCircle{16}, vm::axis::y, "someName")
          | kdl::transform([&](const auto& brushes) {
              REQUIRE(brushes.size() == 8u);
              CHECK(getMergedBounds(brushes) == bounds);

              // Check only one brush to avoid clutter.
              const auto expectedBrush = makeBrush({
                {{105.05776674599576, 64, 14.384730312563047},
                 {110.78036826717545, -64, 0},
                 {110.78036826717545, 64, 0}},
                {{118.2565801614447, 64, 24.491739671365746},
                 {105.05776674599576, -64, 14.384730312563047},
                 {105.05776674599576, 64, 14.384730312563047}},
                {{128, -64, 0},
                 {105.05776674599576, -64, 14.384730312563047},
                 {118.2565801614447, -64, 24.491739671365746}},
                {{128, 64, 0}, {110.78036826717545, -64, 0}, {128, -64, 0}},
                {{128, 64, 0},
                 {105.05776674599576, 64, 14.384730312563047},
                 {110.78036826717545, 64, 0}},
                {{128, 64, 0},
                 {118.2565801614447, -64, 24.491739671365746},
                 {118.2565801614447, 64, 24.491739671365746}},
              });

              CHECK_THAT(
                brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }

      SECTION("Scalable")
      {
        builder.createArch(bounds, 16.0, ScalableCircle{0}, vm::axis::y, "someName")
          | kdl::transform([&](const auto& brushes) {
              REQUIRE(brushes.size() == 7u);
              CHECK(getMergedBounds(brushes) == bounds);

              // Check only one brush to avoid clutter.
              const auto expectedBrush = makeBrush({
                {{112, -64, 12}, {112, 64, 0}, {112, 64, 12}},
                {{128, 64, 16}, {112, -64, 12}, {112, 64, 12}},
                {{128, -64, 16}, {112, -64, 0}, {112, -64, 12}},
                {{128, 64, 0}, {112, -64, 0}, {128, -64, 0}},
                {{128, 64, 16}, {112, 64, 0}, {128, 64, 0}},
                {{128, 64, 16}, {128, -64, 0}, {128, -64, 16}},
              });

              CHECK(kdl::ranges::contains(brushes, expectedBrush));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }
    }

    SECTION("Arch with different tunnel axes")
    {
      SECTION("X axis")
      {
        const auto bounds = vm::bbox3d{{-64, -128, 0}, {64, 128, 64}};
        builder.createArch(bounds, 16.0, EdgeAlignedCircle{8}, vm::axis::x, "someName")
          | kdl::transform([&](const auto& brushes) {
              REQUIRE(brushes.size() == 5u);
              CHECK(getMergedBounds(brushes) == bounds);

              // Check only one brush to avoid clutter.
              const auto expectedBrush = makeBrush({
                {{-64, 112, 16.621124171879767},
                 {-64, 128, 0},
                 {-64, 128, 26.509667991878086}},
                {{64, 112, 16.621124171879767},
                 {-64, 112, 0},
                 {-64, 112, 16.621124171879767}},
                {{64, 128, 26.509667991878086},
                 {-64, 112, 16.621124171879767},
                 {-64, 128, 26.509667991878086}},
                {{64, 128, 0}, {-64, 112, 0}, {64, 112, 0}},
                {{64, 128, 26.509667991878086}, {-64, 128, 0}, {64, 128, 0}},
                {{64, 128, 26.509667991878086},
                 {64, 112, 0},
                 {64, 112, 16.621124171879767}},
              });

              CHECK_THAT(
                brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }

      SECTION("Y axis")
      {
        const auto bounds = vm::bbox3d{{-128, -64, 0}, {128, 64, 64}};
        builder.createArch(bounds, 16.0, EdgeAlignedCircle{8}, vm::axis::y, "someName")
          | kdl::transform([&](const auto& brushes) {
              REQUIRE(brushes.size() == 5u);
              CHECK(getMergedBounds(brushes) == bounds);

              // Check only one brush to avoid clutter.
              const auto expectedBrush = makeBrush({
                {{112, -64, 16.621124171879767},
                 {112, 64, 0},
                 {112, 64, 16.621124171879767}},
                {{128, 64, 26.509667991878086},
                 {112, -64, 16.621124171879767},
                 {112, 64, 16.621124171879767}},
                {{128, -64, 26.509667991878086},
                 {112, -64, 0},
                 {112, -64, 16.621124171879767}},
                {{128, 64, 0}, {112, -64, 0}, {128, -64, 0}},
                {{128, 64, 26.509667991878086}, {112, 64, 0}, {128, 64, 0}},
                {{128, 64, 26.509667991878086},
                 {128, -64, 0},
                 {128, -64, 26.509667991878086}},
              });

              CHECK_THAT(
                brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
            })
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }
    }

    SECTION("Degenerate bounds do not error")
    {
      SECTION("Zero height")
      {
        CHECK(
          builder.createArch(
            vm::bbox3d{{-128, -64, 0}, {128, 64, 0}},
            16.0,
            EdgeAlignedCircle{12},
            vm::axis::x,
            "someName")
          == Result<std::vector<Brush>>{std::vector<Brush>{}});
      }

      SECTION("Zero span")
      {
        CHECK(
          builder.createArch(
            vm::bbox3d{{-128, 0, 0}, {128, 0, 64}},
            16.0,
            EdgeAlignedCircle{12},
            vm::axis::x,
            "someName")
          == Result<std::vector<Brush>>{std::vector<Brush>{}});
      }

      SECTION("Zero extrusion depth")
      {
        CHECK(
          builder.createArch(
            vm::bbox3d{{0, -64, 0}, {0, 64, 64}},
            16.0,
            EdgeAlignedCircle{12},
            vm::axis::x,
            "someName")
          == Result<std::vector<Brush>>{std::vector<Brush>{}});
      }
    }
  }

  SECTION("createSpandrelForArch")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("Edge aligned")
    {
      const auto bounds = vm::bbox3d{{-128, -64, 0}, {128, 64, 64}};
      builder.createSpandrelForArch(
        bounds, 16.0, EdgeAlignedCircle{16}, vm::axis::y, "someName")
        | kdl::transform([&](const auto& brushes) {
            REQUIRE(brushes.size() == 6u);

            // Check only one brush to avoid clutter.
            const auto expectedBrush = makeBrush({
              {{128, 64, 64},
               {108.51316032288942, -64, 36.253087830433365},
               {108.51316032288942, 64, 36.253087830433365}},
              {{128, 64, 12.730391512298111},
               {108.51316032288942, -64, 36.253087830433365},
               {128, -64, 12.730391512298111}},
              {{128, -64, 64},
               {128, -64, 12.730391512298111},
               {108.51316032288942, -64, 36.253087830433365}},
              {{128, 64, 64},
               {108.51316032288942, 64, 36.253087830433365},
               {128, 64, 12.730391512298111}},
              {{128, 64, 64}, {128, -64, 12.730391512298111}, {128, -64, 64}},
            });

            CHECK_THAT(
              brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("Scalable")
    {
      const auto bounds = vm::bbox3d{{-128, -64, 0}, {128, 64, 64}};
      builder.createSpandrelForArch(
        bounds, 16.0, ScalableCircle{0}, vm::axis::y, "someName")
        | kdl::transform([&](const auto& brushes) {
            REQUIRE(brushes.size() == 4u);

            // Check only one brush to avoid clutter.
            const auto expectedBrush = makeBrush({
              {{128, 64, 16}, {112, -64, 48}, {128, -64, 16}},
              {{128, 64, 64}, {112, -64, 48}, {112, 64, 48}},
              {{128, -64, 64}, {128, -64, 16}, {112, -64, 48}},
              {{128, 64, 64}, {112, 64, 48}, {128, 64, 16}},
              {{128, 64, 64}, {128, -64, 16}, {128, -64, 64}},
            });

            CHECK_THAT(
              brushes, Contains(MatchesBrushVertices(expectedBrush, vertexEpsilon)));
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("Along each axis")
    {
      const auto bounds = vm::bbox3d{-64.0, 64.0};
      const auto axis = GENERATE(vm::axis::x, vm::axis::y, vm::axis::z);
      CAPTURE(axis);

      builder.createSpandrelForArch(bounds, 16.0, EdgeAlignedCircle{8}, axis, "someName")
        | kdl::transform([&](const auto& brushes) { CHECK(brushes.size() == 2u); })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("Degenerate bounds do not error")
    {
      const auto bounds = GENERATE(
        vm::bbox3d{{-128, -64, 0}, {128, 64, 0}},
        vm::bbox3d{{-128, 0, 0}, {128, 0, 64}},
        vm::bbox3d{{0, -64, 0}, {0, 64, 64}});

      CHECK(
        builder.createSpandrelForArch(
          bounds, 16.0, EdgeAlignedCircle{12}, vm::axis::x, "someName")
        == Result<std::vector<Brush>>{std::vector<Brush>{}});
    }
  }

  SECTION("createCuboid")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("from a size")
    {
      // the cuboid is centered at the origin
      builder.createCuboid(vm::vec3d{64, 128, 32}, "someName")
        | kdl::transform([](const auto& cuboid) {
            CHECK(cuboid.fullySpecified());
            CHECK(cuboid.bounds() == vm::bbox3d{{-32, -64, -16}, {32, 64, 16}});

            CHECK_THAT(
              cuboid.faces() | std::views::transform([](const auto& face) {
                return face.materialName();
              }),
              RangeEquals(std::vector<std::string>{6u, "someName"}));
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("from bounds")
    {
      const auto bounds = vm::bbox3d{{-16, -32, -64}, {32, 64, 128}};
      builder.createCuboid(bounds, "someName") | kdl::transform([&](const auto& cuboid) {
        CHECK(cuboid.fullySpecified());
        CHECK(cuboid.bounds() == bounds);
      }) | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("with a material per face")
    {
      const auto materialAt = [](const auto& cuboid, const vm::vec3d& normal) {
        const auto faceIndex = cuboid.findFace(normal);
        REQUIRE(faceIndex);
        return cuboid.face(*faceIndex).materialName();
      };

      const auto checkMaterials = [&](const auto& cuboid) {
        CHECK(materialAt(cuboid, vm::vec3d{-1, 0, 0}) == "left");
        CHECK(materialAt(cuboid, vm::vec3d{+1, 0, 0}) == "right");
        CHECK(materialAt(cuboid, vm::vec3d{0, -1, 0}) == "front");
        CHECK(materialAt(cuboid, vm::vec3d{0, +1, 0}) == "back");
        CHECK(materialAt(cuboid, vm::vec3d{0, 0, +1}) == "top");
        CHECK(materialAt(cuboid, vm::vec3d{0, 0, -1}) == "bottom");
      };

      SECTION("from a size")
      {
        builder.createCuboid(
          vm::vec3d{64, 64, 64}, "left", "right", "front", "back", "top", "bottom")
          | kdl::transform(checkMaterials)
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }

      SECTION("from bounds")
      {
        builder.createCuboid(
          vm::bbox3d{{-16, -32, -64}, {32, 64, 128}},
          "left",
          "right",
          "front",
          "back",
          "top",
          "bottom")
          | kdl::transform(checkMaterials)
          | kdl::transform_error([](const auto& e) { FAIL(e); });
      }
    }
  }

  SECTION("createCone")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    const auto bounds = vm::bbox3d{{-32, -32, -32}, {32, 32, 32}};

    SECTION("edge aligned")
    {
      builder.createCone(bounds, EdgeAlignedCircle{4}, vm::axis::z, "someName")
        | kdl::transform([&](const auto& cone) {
            CHECK(cone.fullySpecified());
            CHECK(cone.bounds() == bounds);

            // one face per side of the base circle, plus the base itself
            CHECK(cone.faceCount() == 5u);

            const auto expectedCone = makeBrush({
              {{-32, -32, -32}, {-32, 32, -32}, {0, 0, 32}},
              {{-32, 32, -32}, {32, 32, -32}, {0, 0, 32}},
              {{32, 32, -32}, {32, -32, -32}, {0, 0, 32}},
              {{32, -32, -32}, {-32, -32, -32}, {0, 0, 32}},
              {{-32, -32, -32}, {32, -32, -32}, {32, 32, -32}},
            });
            CHECK_THAT(cone, MatchesBrushVertices(expectedCone, vertexEpsilon));
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("along each axis")
    {
      const auto axis = GENERATE(vm::axis::x, vm::axis::y, vm::axis::z);
      CAPTURE(axis);

      builder.createCone(bounds, VertexAlignedCircle{6}, axis, "someName")
        | kdl::transform([&](const auto& cone) {
            CHECK(cone.fullySpecified());
            CHECK(cone.faceCount() == 7u);
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }
  }

  SECTION("createUvSphere")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    const auto bounds = vm::bbox3d{{-32, -32, -32}, {32, 32, 32}};

    SECTION("aligned")
    {
      const auto circleShape =
        GENERATE(CircleShape{EdgeAlignedCircle{8}}, CircleShape{VertexAlignedCircle{8}});

      builder.createUvSphere(bounds, circleShape, 2, vm::axis::z, "someName")
        | kdl::transform([&](const auto& sphere) {
            CHECK(sphere.fullySpecified());
            CHECK(vm::approx{bounds, vertexEpsilon} == sphere.bounds());

            CHECK_THAT(
              sphere.faces() | std::views::transform([](const auto& face) {
                return face.materialName();
              }),
              RangeEquals(std::vector<std::string>{sphere.faceCount(), "someName"}));
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("scalable")
    {
      builder.createUvSphere(bounds, ScalableCircle{0}, 2, vm::axis::z, "someName")
        | kdl::transform([&](const auto& sphere) {
            CHECK(sphere.fullySpecified());
            CHECK(vm::approx{bounds, vertexEpsilon} == sphere.bounds());
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }
  }

  SECTION("createIcoSphere")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    const auto bounds = vm::bbox3d{{-32, -32, -32}, {32, 32, 32}};

    // 1 is the least number of iterations sphereMesh accepts; the base icosahedron
    // (0 iterations) is unreachable through this API, see BasicShapes.h
    SECTION("with one iteration")
    {
      builder.createIcoSphere(bounds, 1, "someName")
        | kdl::transform([&](const auto& sphere) {
            CHECK(sphere.fullySpecified());
            CHECK(vm::approx{bounds, vertexEpsilon} == sphere.bounds());

            // every one of the icosahedron's 20 triangles is split into four
            CHECK(sphere.faceCount() == 80u);
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }
  }

  SECTION("createRoof")
  {
    const auto mapFormat = GENERATE(MapFormat::Standard, MapFormat::Valve);
    const auto builder = BrushBuilder{mapFormat, worldBounds};

    // roofs sit on walls, so the bounds are neither centered nor at z=0
    const auto bounds = vm::bbox3d{{32, -64, 96}, {288, 128, 208}};
    const auto center = bounds.center();
    const auto createRoof = [&](
                              const vm::bbox3d& roofBounds,
                              const RoofType type,
                              const std::optional<double> thickness,
                              const std::optional<vm::vec3d>& direction) {
      return builder.createRoof(
               roofBounds,
               {.type = type, .thickness = thickness, .direction = direction},
               {},
               "someName",
               "someName")
             | kdl::value();
    };

    // The height of the roof above the bottom of the bounds, at an offset from the center
    const auto heightAt = [&](const auto& brushes, const double x, const double y) {
      const auto ray = vm::ray3d{{center.x() + x, center.y() + y, 1024}, {0, 0, -1}};
      auto result = 0.0;
      for (const auto& brush : brushes)
      {
        for (const auto& face : brush.faces())
        {
          if (const auto distance = face.intersectWithRay(ray))
          {
            result = std::max(result, 1024.0 - *distance - bounds.min.z());
          }
        }
      }
      return result;
    };

    SECTION("Solid roofs are a single brush")
    {
      const auto type = GENERATE(from_range(RoofTypes));
      CAPTURE(type);

      const auto roof = createRoof(bounds, type, std::nullopt, std::nullopt);
      CHECK(roof.size() == 1);
      CHECK(getMergedBounds(roof) == bounds);
    }

    SECTION("Slopes")
    {
      const auto thickness = GENERATE(std::optional<double>{}, std::optional{16.0});
      const auto eave = thickness.value_or(0.0);
      const auto halfway = vm::approx{(112.0 + eave) / 2.0};
      CAPTURE(thickness);

      SECTION("Gable")
      {
        const auto roof = createRoof(bounds, RoofType::Gable, thickness, std::nullopt);
        CHECK(heightAt(roof, 127, 48) == halfway);
        CHECK(heightAt(roof, 127, -48) == halfway);
        CHECK(heightAt(roof, -127, 48) == halfway);
        CHECK(heightAt(roof, -127, -48) == halfway);
      }

      SECTION("Gable with a direction")
      {
        const auto direction = GENERATE(vm::vec3d{1, 0, 0}, vm::vec3d{-1, 0, 0});
        const auto roof = createRoof(bounds, RoofType::Gable, thickness, direction);
        CHECK(heightAt(roof, 64, 95) == halfway);
        CHECK(heightAt(roof, 64, -95) == halfway);
        CHECK(heightAt(roof, -64, 95) == halfway);
        CHECK(heightAt(roof, -64, -95) == halfway);
      }

      SECTION("Hip")
      {
        // the direction doesn't matter
        const auto direction = GENERATE(vm::vec3d{1, 0, 0}, vm::vec3d{0, 1, 0});
        const auto roof = createRoof(bounds, RoofType::Hip, thickness, direction);
        CHECK(heightAt(roof, 1, 48) == halfway);
        CHECK(heightAt(roof, 1, -48) == halfway);
        CHECK(heightAt(roof, 80, 1) == halfway);
        CHECK(heightAt(roof, -80, 1) == halfway);
      }

      SECTION("Bent slopes")
      {
        // where the slopes bend, by the fraction of the way up and of the height
        using T = std::tuple<RoofType, double, double>;
        const auto [type, way, height] = GENERATE(
          values<T>({
            {RoofType::Gambrel, 0.5, 0.75},
            {RoofType::Mansard, 0.25, 0.75},
            {RoofType::Barrel, 1.0 - std::sqrt(0.5), std::sqrt(0.5)},
            {RoofType::Dome, 1.0 - std::sqrt(0.5), std::sqrt(0.5)},
          }));
        CAPTURE(type);

        // the roof rises across the shorter side, which is 192 units long; the points are
        // just off the bend, because a ray along an edge between two parts can miss both
        const auto roof = createRoof(bounds, type, thickness, std::nullopt);
        const auto bend = vm::approx{eave + (112.0 - eave) * height, 0.01};
        CHECK(heightAt(roof, 1, 96.0 * (1.0 - way) + 0.001) == bend);
        CHECK(heightAt(roof, 1, -96.0 * (1.0 - way) - 0.001) == bend);
      }

      SECTION("Shed")
      {
        const auto direction = GENERATE(
          vm::vec3d{1, 0, 0},
          vm::vec3d{-1, 0, 0},
          vm::vec3d{0, 1, 0},
          vm::vec3d{0, -1, 0});
        CAPTURE(direction);

        const auto roof = createRoof(bounds, RoofType::Shed, thickness, direction);
        const auto high = direction * bounds.size() / 4.0;
        const auto rise = 112.0 - eave;
        CHECK(heightAt(roof, high.x(), high.y()) == vm::approx{eave + rise * 0.75});
        CHECK(heightAt(roof, -high.x(), -high.y()) == vm::approx{eave + rise * 0.25});
      }
    }

    SECTION(
      "A shed roof without a direction rises across the shorter side, towards +X or +Y")
    {
      using T = std::tuple<vm::bbox3d, vm::vec3d>;
      const auto [shedBounds, highCorner] = GENERATE(
        values<T>({
          {vm::bbox3d{{0, 0, 0}, {256, 128, 64}}, vm::vec3d{0, 128, 64}},
          {vm::bbox3d{{0, 0, 0}, {128, 256, 64}}, vm::vec3d{128, 0, 64}},
        }));
      CAPTURE(shedBounds);

      const auto roof =
        createRoof(shedBounds, RoofType::Shed, std::nullopt, std::nullopt);
      REQUIRE(roof.size() == 1);
      CHECK(roof.front().hasVertex(highCorner));
    }

    SECTION("A floor plan limits the roof to its outline, and the roof fills the bounds")
    {
      const auto type = GENERATE(from_range(RoofTypes));
      const auto thickness = GENERATE(std::optional<double>{}, std::optional{16.0});
      CAPTURE(type, thickness);

      // an L that leaves out the corner beyond x=128 and y=32
      const auto floorPlan = std::vector<std::vector<vm::vec2d>>{
        {{32, -64}, {288, -64}, {288, 32}, {128, 32}, {128, 128}, {32, 128}}};
      const auto roof = builder.createRoof(
                          bounds,
                          {.type = type, .thickness = thickness},
                          floorPlan,
                          "someName",
                          "someName")
                        | kdl::value();

      auto vertices = std::vector<vm::vec3d>{};
      for (const auto& brush : roof)
      {
        const auto positions = brush.vertexPositions();
        vertices.insert(vertices.end(), positions.begin(), positions.end());
      }
      CHECK(std::ranges::none_of(vertices, [](const auto& v) {
        return v.x() > 128.0 + 1e-6 && v.y() > 32.0 + 1e-6;
      }));
      CHECK(
        std::ranges::max(vertices, {}, [](const auto& v) { return v.z(); }).z()
        == vm::approx{bounds.max.z()});
    }

    SECTION("With an overhang, the walls are as far inside the eaves, which hang lower")
    {
      const auto roof =
        builder.createRoof(
          bounds, {.type = RoofType::Hip, .overhang = 16.0}, {}, "someName", "someName")
        | kdl::value();
      CHECK(getMergedBounds(roof) == bounds);

      const auto isCovered = [&](const vm::vec3d& point) {
        return std::ranges::any_of(
          roof, [&](const auto& brush) { return brush.containsPoint(point); });
      };
      // the eaves reach down to the bottom of the bounds, but the space inside the walls
      // doesn't
      CHECK(isCovered({center.x(), bounds.min.y() + 15, bounds.min.z() + 1}));
      CHECK(!isCovered({center.x(), bounds.min.y() + 17, bounds.min.z() + 1}));
    }

    SECTION("Hollow roofs")
    {
      const auto type = GENERATE(from_range(RoofTypes));
      CAPTURE(type);

      SECTION("consist of slopes and walls")
      {
        // every slope is cut where it bends, and a flat roof is one slab with a rim
        const auto slopes =
          type == RoofType::Gable || type == RoofType::Gambrel || type == RoofType::Barrel
            ? 2u
          : type == RoofType::Shed ? 1u
          : type == RoofType::Flat ? 1u
                                   : 4u;
        const auto bends = type == RoofType::Gambrel || type == RoofType::Mansard ? 2u
                           : type == RoofType::Barrel || type == RoofType::Dome   ? 8u
                                                                                  : 1u;
        const auto walls = type == RoofType::Shed   ? 3u
                           : type == RoofType::Flat ? 4u
                                                    : 4u - slopes;

        const auto roof = createRoof(bounds, type, 16.0, std::nullopt);
        CHECK(roof.size() == slopes * bends + walls);
        CHECK(getMergedBounds(roof) == bounds);

        // the space below the roof is empty
        CHECK(std::ranges::none_of(roof, [&](const auto& brush) {
          return brush.containsPoint({center.x(), center.y(), bounds.min.z() + 32});
        }));

        if (type != RoofType::Shed && type != RoofType::Barrel && type != RoofType::Dome)
        {
          CHECK(std::ranges::all_of(roof, [](const auto& brush) {
            return std::ranges::all_of(brush.vertexPositions(), [](const auto& position) {
              return position == vm::round(position);
            });
          }));
        }
      }

      SECTION("are closed at the sides, and their parts do not overlap")
      {
        const auto direction = GENERATE(
          std::optional<vm::vec3d>{},
          std::optional{vm::vec3d{-1, 0, 0}},
          std::optional{vm::vec3d{0, 1, 0}});
        CAPTURE(direction);

        const auto roof = createRoof(bounds, type, 16.0, direction);
        const auto solidRoof = createRoof(bounds, type, std::nullopt, direction).front();

        // points just inside each side of the bounds and in between, off the grid
        const auto samples = [](const double min, const double max) {
          auto result = std::vector<double>{max - 0.5};
          for (auto value = min + 0.5; value < max - 0.5; value += 7.0)
          {
            result.push_back(value);
          }
          return result;
        };

        auto overlaps = 0;
        auto gaps = 0;
        for (const auto x : samples(bounds.min.x(), bounds.max.x()))
        {
          for (const auto y : samples(bounds.min.y(), bounds.max.y()))
          {
            for (const auto z : samples(bounds.min.z(), bounds.max.z()))
            {
              const auto point = vm::vec3d{x, y, z};
              // parts share faces, so a point on a face isn't inside both
              const auto partsAround =
                std::ranges::count_if(roof, [&](const auto& brush) {
                  return std::ranges::all_of(brush.faces(), [&](const auto& face) {
                    return face.boundary().point_status(point) == vm::plane_status::below;
                  });
                });
              const auto covered = std::ranges::any_of(
                roof, [&](const auto& brush) { return brush.containsPoint(point); });
              // below a steep eave, the open space under the roof reaches the side
              const auto onSide = (x < bounds.min.x() + 1 || x > bounds.max.x() - 1
                                   || y < bounds.min.y() + 1 || y > bounds.max.y() - 1)
                                  && z > bounds.min.z() + 16.0;
              overlaps += partsAround > 1 ? 1 : 0;
              gaps += onSide && !covered && solidRoof.containsPoint(point) ? 1 : 0;
            }
          }
        }
        CHECK(overlaps == 0);
        CHECK(gaps == 0);
      }

      SECTION("are solid if there is no space for a hollow")
      {
        CHECK(createRoof(bounds, type, 96.0, std::nullopt).size() == 1);
        CHECK(
          createRoof(vm::bbox3d{{0, 0, 0}, {256, 256, 16}}, type, 16.0, std::nullopt)
            .size()
          == 1);
      }
    }

    SECTION("The material runs down every slope and starts at its bottom")
    {
      const auto type = GENERATE(from_range(RoofTypes));
      const auto height = GENERATE(64.0, 256.0);
      const auto direction = GENERATE(vm::vec3d{1, 0, 0}, vm::vec3d{0, -1, 0});
      const auto thickness = GENERATE(std::optional<double>{}, std::optional{16.0});
      CAPTURE(mapFormat, type, height, direction, thickness);

      const auto roof = createRoof(
        vm::bbox3d{{-128, -96, 0}, {128, 96, height}}, type, thickness, direction);
      for (const auto& brush : roof)
      {
        for (const auto& face : brush.faces())
        {
          // includes the undersides of hollow roofs
          const auto& normal = face.normal();
          if (normal.z() != 0.0 && std::abs(normal.z()) < 1.0)
          {
            // moving down the slope moves down the material, but not sideways
            const auto down = normal * normal.z() - vm::vec3d{0, 0, 1};
            CHECK(vm::dot(face.vAxis(), down) > 0.0);
            CHECK(vm::dot(face.uAxis(), down) == vm::approx{0.0});

            // a row of roof tiles starts at the bottom of the slope
            const auto bottom = std::ranges::min(
              face.vertexPositions(), {}, [](const auto& p) { return p.z(); });
            CHECK(face.uvCoords(bottom).y() == vm::approx{0.0f, 0.001f});
          }
        }
      }
    }

    SECTION("Degenerate bounds do not error")
    {
      const auto type = GENERATE(from_range(RoofTypes));
      const auto thickness = GENERATE(std::optional<double>{}, std::optional{16.0});
      // a tiny floor has no slopes that are large enough to keep
      const auto size = GENERATE(
        vm::vec3d{0, 64, 64},
        vm::vec3d{64, 0, 64},
        vm::vec3d{64, 64, 0},
        vm::vec3d{0.001, 0.001, 64});
      CHECK(
        createRoof(vm::bbox3d{vm::vec3d{0, 0, 0}, size}, type, thickness, std::nullopt)
          .empty());
    }
  }

  SECTION("createRoof on a floor plan")
  {
    const auto mapFormat = GENERATE(MapFormat::Standard, MapFormat::Valve);
    const auto builder = BrushBuilder{mapFormat, worldBounds};
    CAPTURE(mapFormat);

    // an L of two wings that are 96 units wide, with walls that are 96 units high
    const auto plan = std::vector<std::vector<vm::vec2d>>{
      {{0, 0}, {256, 0}, {256, 96}, {96, 96}, {96, 256}, {0, 256}}};
    const auto createRoof = [&](
                              const std::vector<std::vector<vm::vec2d>>& floorPlan,
                              const RoofType type,
                              const std::optional<double> thickness,
                              const RoofShape& shape = {}) {
      auto withType = shape;
      withType.type = type;
      withType.thickness = thickness;
      withType.pitch = 0.5;
      return builder.createRoof(floorPlan, 96.0, withType, "someName", "wallName")
             | kdl::value();
    };

    const auto heightAt = [](const auto& brushes, const double x, const double y) {
      const auto ray = vm::ray3d{{x, y, 1024}, {0, 0, -1}};
      auto result = 0.0;
      for (const auto& brush : brushes)
      {
        for (const auto& face : brush.faces())
        {
          if (const auto distance = face.intersectWithRay(ray))
          {
            result = std::max(result, 1024.0 - *distance);
          }
        }
      }
      return result;
    };

    // how many parts a point is inside of; parts share faces, so a point on a face isn't
    // inside both
    const auto partsAround = [](const auto& brushes, const vm::vec3d& point) {
      return std::ranges::count_if(brushes, [&](const auto& brush) {
        return std::ranges::all_of(brush.faces(), [&](const auto& face) {
          return face.boundary().point_status(point) == vm::plane_status::below;
        });
      });
    };

    // the points are off the ridges, because a ray along an edge can hit the wrong face
    SECTION("A hip roof rises from every wall, with a valley between the wings")
    {
      const auto roof = createRoof(plan, RoofType::Hip, std::nullopt);
      CHECK(heightAt(roof, 40, 200) == vm::approx{96.0 + 20.0});
      CHECK(heightAt(roof, 200, 40) == vm::approx{96.0 + 20.0});
      CHECK(heightAt(roof, 250, 40) == vm::approx{96.0 + 3.0});
      // on the valley
      CHECK(heightAt(roof, 72, 72) == vm::approx{96.0 + 12.0});
    }

    SECTION("A gable roof has a gable at the end of every wing")
    {
      const auto roof = createRoof(plan, RoofType::Gable, std::nullopt);
      CHECK(heightAt(roof, 250, 40) == vm::approx{96.0 + 20.0});
      CHECK(heightAt(roof, 40, 250) == vm::approx{96.0 + 20.0});
      CHECK(heightAt(roof, 250, 24) == vm::approx{96.0 + 12.0});
    }

    SECTION("Hollow roofs close their gables, and their parts do not overlap")
    {
      const auto type = GENERATE(from_range(RoofTypes));
      const auto overhang = GENERATE(0.0, 16.0);
      CAPTURE(type, overhang);

      const auto roof = createRoof(plan, type, 16.0, {.overhang = overhang});
      auto overlaps = 0;
      for (auto x = 0.5 - overhang; x < 256.0; x += 7.0)
      {
        for (auto y = 0.5 - overhang; y < 256.0; y += 7.0)
        {
          for (auto z = 96.5 - overhang; z < 200.0; z += 7.0)
          {
            overlaps += partsAround(roof, {x, y, z}) > 1 ? 1 : 0;
          }
        }
      }
      CHECK(overlaps == 0);

      if (type == RoofType::Gable)
      {
        // below the ridge at the end of each wing
        CHECK(partsAround(roof, {255.5, 48.5, 110}) == 1);
        CHECK(partsAround(roof, {48.5, 255.5, 110}) == 1);
        // the space below the roof is empty
        CHECK(partsAround(roof, {48.5, 48.5, 110}) == 0);
      }
    }

    SECTION("An overhang leaves the roof above the walls as it is, and its eaves lower")
    {
      const auto type = GENERATE(
        RoofType::Gable,
        RoofType::Hip,
        RoofType::Shed,
        RoofType::Gambrel,
        RoofType::Mansard,
        RoofType::Barrel,
        RoofType::Dome);
      const auto thickness = GENERATE(std::optional<double>{}, std::optional{16.0});
      CAPTURE(type, thickness);

      const auto roof = createRoof(plan, type, thickness);
      const auto withOverhang = createRoof(plan, type, thickness, {.overhang = 16});
      for (const auto& [x, y] : std::vector<std::pair<double, double>>{
             {40, 200}, {200, 40}, {250, 40}, {72, 72}, {8, 128}, {120, 30}})
      {
        CAPTURE(x, y);
        CHECK(heightAt(withOverhang, x, y) == vm::approx{heightAt(roof, x, y)});
      }

      // the eaves continue the roof at its pitch, so halfway out, they are 0.5 * 8 lower
      // than at the walls
      const auto eave = thickness.value_or(0.0);
      if (risesFromAllSides(type))
      {
        CHECK(heightAt(withOverhang, -8, 128) == vm::approx{96.0 + eave - 4.0});
      }
      CHECK(heightAt(withOverhang, -17, 128) == 0.0);
      CHECK(
        getMergedBounds(withOverhang)->min == vm::approx{vm::vec3d{-16, -16, 96 - 8}});
    }

    SECTION("The gables stick out as well, and their walls stand on the walls")
    {
      const auto roof = createRoof(plan, RoofType::Gable, 16.0, {.overhang = 16});
      const auto bounds = getMergedBounds(roof).value();
      CHECK(bounds.min.xy() == vm::approx{vm::vec2d{-16, -16}});
      CHECK(bounds.max.xy() == vm::approx{vm::vec2d{272, 272}});

      // below the ridge at the end of each wing, inside and outside the walls
      CHECK(partsAround(roof, {255.5, 48.5, 110}) == 1);
      CHECK(partsAround(roof, {48.5, 255.5, 110}) == 1);
      CHECK(partsAround(roof, {256.5, 48.5, 110}) == 0);
    }

    SECTION("A floor plan that is too narrow for the overhang has no roof")
    {
      // the walls of the notch would meet where the eaves stick out into it
      const auto u = std::vector<std::vector<vm::vec2d>>{
        {{0, 0},
         {256, 0},
         {256, 256},
         {160, 256},
         {160, 96},
         {96, 96},
         {96, 256},
         {0, 256}}};
      const auto createU = [&](const double overhang) {
        return builder.createRoof(
          u, 96.0, {.type = RoofType::Hip, .overhang = overhang}, "someName", "wallName");
      };
      CHECK(createU(16.0).is_success());
      CHECK(createU(32.0).is_error());
    }

    SECTION("Gable walls get the wall material")
    {
      const auto roof = createRoof(plan, RoofType::Gable, 16.0);
      const auto materialAt = [&](const vm::vec3d& point) {
        const auto brush = std::ranges::find_if(
          roof, [&](const auto& b) { return b.containsPoint(point); });
        REQUIRE(brush != roof.end());
        return brush->face(0).materialName();
      };
      // just inside the gable at the end of the east wing, and in a slope
      CHECK(materialAt({250, 48, 100}) == "wallName");
      CHECK(materialAt({128, 8, 104}) == "someName");
    }

    SECTION("The upright faces of a solid roof, such as its gable ends, are wall")
    {
      const auto roof = createRoof(plan, RoofType::Gable, std::nullopt, {.overhang = 16});
      auto walls = 0;
      for (const auto& brush : roof)
      {
        for (const auto& face : brush.faces())
        {
          const auto isUpright = std::abs(face.normal().z()) < 1e-6;
          CHECK((face.materialName() == "wallName") == isUpright);
          walls += isUpright ? 1 : 0;
        }
      }
      CHECK(walls > 0);
    }

    SECTION(
      "A wall against a higher part of the building doesn't rise, stick out or get "
      "a gable wall or rim")
    {
      // the end of the east wing stands against a higher part
      const auto fixedWalls = std::vector<bool>{false, true, false, false, false, false};
      const auto create = [&](const RoofType type, const RoofShape& shape) {
        auto withType = shape;
        withType.type = type;
        withType.thickness = 16.0;
        withType.pitch = 0.5;
        return builder.createRoof(
                 plan, 96.0, withType, "someName", "wallName", fixedWalls)
               | kdl::value();
      };

      const auto hip = create(RoofType::Hip, {.overhang = 16});
      const auto bounds = getMergedBounds(hip).value();
      CHECK(bounds.min.x() == vm::approx{-16.0});
      CHECK(bounds.max.x() == vm::approx{256.0});
      CHECK(heightAt(hip, 250, 40) == vm::approx{heightAt(hip, 200, 40)});

      CHECK(partsAround(create(RoofType::Gable, {}), {250, 40, 100}) == 0);
      CHECK(partsAround(create(RoofType::Gable, {}), {40, 250, 100}) == 1);

      const auto flat = create(RoofType::Flat, {.rim = 32});
      CHECK(partsAround(flat, {250, 48, 96 + 16 + 8}) == 0);
      CHECK(partsAround(flat, {48, 250, 96 + 16 + 8}) == 1);
    }

    SECTION("A flat roof is a slab with a rim of wall around it")
    {
      const auto overhang = GENERATE(0.0, 16.0);
      CAPTURE(overhang);

      const auto roof =
        createRoof(plan, RoofType::Flat, 16.0, {.overhang = overhang, .rim = 32.0});
      // the slab sits on the walls, and the rim on its edge
      CHECK(heightAt(roof, 40, 200) == vm::approx{96.0 + 16.0});
      CHECK(heightAt(roof, 200, 40) == vm::approx{96.0 + 16.0});
      CHECK(heightAt(roof, 8 - overhang, 128) == vm::approx{96.0 + 16.0 + 32.0});
      CHECK(heightAt(roof, 24 - overhang, 128) == vm::approx{96.0 + 16.0});

      // the rim is wall, and so are the sides of the slab
      const auto isWall = [](const auto& face) {
        return face.materialName() == "wallName";
      };
      CHECK(
        std::ranges::count_if(
          roof,
          [&](const auto& brush) { return std::ranges::all_of(brush.faces(), isWall); })
        == 6);
      for (const auto& brush : roof)
      {
        for (const auto& face : brush.faces())
        {
          CHECK(
            isWall(face)
            == (std::abs(face.normal().z()) < 0.5 || std::ranges::all_of(brush.faces(), isWall)));
        }
      }
    }

    SECTION("Rounding errors in the floor plan don't break hollow roofs")
    {
      // the ridge isn't quite level, so a slope ends in a sliver
      const auto e = GENERATE(1e-6, 1e-5, 3e-5, 1e-4);
      CAPTURE(e);
      CHECK_NOTHROW(createRoof(
        std::vector<std::vector<vm::vec2d>>{{{0, 0}, {256, 0}, {256, 128}, {0, 128 + e}}},
        RoofType::Gable,
        16.0));
    }

    SECTION("Hollow roofs close every wall that doesn't rise")
    {
      const auto roof =
        createRoof(plan, RoofType::Shed, 16.0, {.direction = vm::vec3d{0, 1, 0}});
      // the middle of every wall but the one at the bottom, just inside and above it
      for (const auto& point : std::vector<vm::vec3d>{
             {248, 48, 97}, {176, 88, 97}, {88, 176, 97}, {48, 248, 97}, {8, 128, 97}})
      {
        CAPTURE(point);
        CHECK(partsAround(roof, point) == 1);
      }
    }

    SECTION("A gable roof with a direction has gables at the wing ends that face across")
    {
      const auto roof = createRoof(
        plan, RoofType::Gable, std::nullopt, {.direction = vm::vec3d{0, 1, 0}});
      // the end of the east wing is a gable
      CHECK(heightAt(roof, 250, 40) == vm::approx{96.0 + 20.0});
      // the inner wall of the L faces across, but doesn't end a wing
      CHECK(heightAt(roof, 90, 200) == vm::approx{96.0 + 3.0});
    }

    SECTION("A shed roof on a turned building has a single slope")
    {
      // a building that is turned by 45 degrees
      const auto roof = createRoof(
        std::vector<std::vector<vm::vec2d>>{{{0, 0}, {128, 128}, {64, 192}, {-64, 64}}},
        RoofType::Shed,
        std::nullopt);

      auto slopes = 0;
      for (const auto& brush : roof)
      {
        for (const auto& face : brush.faces())
        {
          const auto z = std::abs(face.normal().z());
          slopes += z > 1e-6 && z < 1.0 - 1e-6 ? 1 : 0;
        }
      }
      CHECK(slopes == 1);
    }

    SECTION("A courtyard is a hole in the floor plan")
    {
      const auto roof = createRoof(
        std::vector<std::vector<vm::vec2d>>{
          {{0, 0}, {256, 0}, {256, 256}, {0, 256}},
          {{64, 64}, {64, 192}, {192, 192}, {192, 64}}},
        RoofType::Hip,
        std::nullopt);
      CHECK(heightAt(roof, 28, 128) == vm::approx{96.0 + 14.0});
      CHECK(heightAt(roof, 128, 128) == 0.0);
    }

    SECTION("The rows of the material run along the eaves of turned walls")
    {
      // a building that is turned by 30 degrees
      const auto [c, s] =
        std::pair{std::cos(vm::Cd::pi() / 6.0), std::sin(vm::Cd::pi() / 6.0)};
      const auto turn = [&](const double x, const double y) {
        return vm::vec2d{c * x - s * y, s * x + c * y};
      };
      const auto turnedPlan = std::vector<std::vector<vm::vec2d>>{
        {turn(0, 0), turn(256, 0), turn(256, 128), turn(0, 128)}};
      const auto type = GENERATE(RoofType::Gable, RoofType::Hip, RoofType::Dome);
      const auto thickness = GENERATE(std::optional<double>{}, std::optional{16.0});
      CAPTURE(type, thickness);

      const auto roof = createRoof(turnedPlan, type, thickness);
      const auto center = turn(128, 64);
      CHECK(heightAt(roof, center.x(), center.y()) > 96.0 + 31.0);

      for (const auto& brush : roof)
      {
        for (const auto& face : brush.faces())
        {
          const auto& normal = face.normal();
          if (std::abs(normal.z()) > 1e-6 && std::abs(normal.z()) < 1.0 - 1e-6)
          {
            // with the Standard format, the material can't also run straight down a
            // turned slope, because it is projected onto an axis plane
            const auto down = normal * normal.z() - vm::vec3d{0, 0, 1};
            const auto eaves = vm::cross(normal, vm::vec3d{0, 0, 1});
            CHECK(vm::dot(face.vAxis(), down) > 0.0);
            CHECK(vm::dot(face.vAxis(), eaves) == vm::approx{0.0, 1e-4});

            const auto bottom = std::ranges::min(
              face.vertexPositions(), {}, [](const auto& p) { return p.z(); });
            CHECK(face.uvCoords(bottom).y() == vm::approx{0.0f, 0.001f});
          }
        }
      }
    }
  }

  SECTION("createRockFormation")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("Thin or small bounds do not error")
    {
      // Rounding to the integer grid flattens some of the pieces in these bounds.
      const auto type = GENERATE(from_range(RockTypes));
      const auto bounds = GENERATE(
        vm::bbox3d{{0, 0, 0}, {64, 64, 2}},
        vm::bbox3d{{0, 0, 0}, {2, 64, 64}},
        vm::bbox3d{{0, 0, 0}, {2, 2, 2}},
        vm::bbox3d{{0, 0, 0}, {0.5, 0.5, 0.5}});
      const auto detail = GENERATE(0.0, 0.5, 1.0);
      const auto seed = GENERATE(uint32_t{0}, uint32_t{1});

      CAPTURE(type, bounds, detail, seed);

      builder.createRockFormation(bounds, type, detail, seed, "someName")
        | kdl::transform([](const auto& brushes) {
            for (const auto& brush : brushes)
            {
              CHECK(brush.fullySpecified());
            }
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }
  }

  SECTION("createBrush")
  {
    auto builder = BrushBuilder{MapFormat::Standard, worldBounds};

    SECTION("from points")
    {
      builder.createBrush(
        std::vector<vm::vec3d>{
          {-64, -64, -64},
          {-64, -64, +64},
          {-64, +64, -64},
          {-64, +64, +64},
          {+64, -64, -64},
          {+64, -64, +64},
          {+64, +64, -64},
          {+64, +64, +64},
        },
        "someName")
        | kdl::transform([](const auto& brush) {
            CHECK(brush.fullySpecified());
            CHECK(brush.bounds() == vm::bbox3d{-64.0, +64.0});
            CHECK(brush.faceCount() == 6u);
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("ignores points inside the hull")
    {
      builder.createBrush(
        std::vector<vm::vec3d>{
          {-64, -64, -64},
          {-64, -64, +64},
          {-64, +64, -64},
          {-64, +64, +64},
          {+64, -64, -64},
          {+64, -64, +64},
          {+64, +64, -64},
          {+64, +64, +64},
          {0, 0, 0},
        },
        "someName")
        | kdl::transform([](const auto& brush) {
            CHECK(brush.bounds() == vm::bbox3d{-64.0, +64.0});
            CHECK(brush.faceCount() == 6u);
          })
        | kdl::transform_error([](const auto& e) { FAIL(e); });
    }

    SECTION("fails for a degenerate point set")
    {
      const auto points = GENERATE(
        std::vector<vm::vec3d>{},
        std::vector<vm::vec3d>{{0, 0, 0}},
        std::vector<vm::vec3d>{{0, 0, 0}, {64, 0, 0}},
        std::vector<vm::vec3d>{{0, 0, 0}, {64, 0, 0}, {0, 64, 0}});

      CHECK(builder.createBrush(points, "someName").is_error());
    }

    SECTION("fails for an empty polyhedron")
    {
      CHECK(builder.createBrush(Polyhedron3{}, "someName").is_error());
    }

    SECTION("takes the plane points of faces of source brushes on the same plane")
    {
      const auto source =
        builder.createCuboid(vm::bbox3d{{-64, -32, -16}, {64, 32, 16}}, "someName")
        | kdl::value();
      const auto polyhedron = Polyhedron3{source.vertexPositions()};

      const auto brush =
        builder.createBrush(polyhedron, "someName", {&source}) | kdl::value();
      REQUIRE(brush.faceCount() == source.faceCount());

      for (const auto& face : brush.faces())
      {
        CAPTURE(face.boundary());

        const auto sourceFaceIndex = source.findFace(face.boundary());
        REQUIRE(sourceFaceIndex);
        CHECK(face.points() == source.face(*sourceFaceIndex).points());
      }
    }
  }
}

} // namespace tb::mdl
