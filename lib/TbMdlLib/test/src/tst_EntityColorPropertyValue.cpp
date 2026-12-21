/*
 Copyright (C) 2025 Kristian Duske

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

#include "mdl/CatchConfig.h"
#include "mdl/EntityColorPropertyValue.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{

TEST_CASE("parseEntityColorPropertyValue without a declared range")
{
  using Bytes = std::optional<std::tuple<int, int, int>>;
  const auto toBytes = [](const std::string& value) -> Bytes {
    return parseEntityColorPropertyValue(value) | kdl::transform([](const auto& parsed) {
             const auto rgb = parsed.color.template to<RgbB>();
             return Bytes{std::tuple{
               int(rgb.template get<ColorChannel::r>()),
               int(rgb.template get<ColorChannel::g>()),
               int(rgb.template get<ColorChannel::b>())}};
           })
           | kdl::value_or(std::nullopt);
  };

  // An entity definition declares one range, and maps are written in whichever the
  // compilers accept, which is either. Read by the declared range alone, "255 240 220"
  // declared as 0..1 fails, and "1 0.94 0.86" declared as 0..255 comes out near black.
  SECTION("a color written in bytes")
  {
    CHECK(toBytes("255 240 220") == std::tuple{255, 240, 220});
  }

  SECTION("a color written as factors")
  {
    CHECK(toBytes("1 0.94 0.86") == std::tuple{255, 239, 219});
  }

  SECTION("the components a game keeps after the color are preserved")
  {
    CHECK(
      parseEntityColorPropertyValue("255 240 220 0.5")
      == Result<EntityColorPropertyValue>{
        EntityColorPropertyValue{RgbB{255, 240, 220}, {0.5f}}});
  }

  SECTION("a value which is not a color")
  {
    CHECK(parseEntityColorPropertyValue("red").is_error());
  }
}

TEST_CASE("isColorProperty")
{
  const auto entityDefinition = EntityDefinition{
    "some_entity",
    Color{},
    "",
    {
      PropertyDefinition{"tint", PropertyValueTypes::Color<RgbB>{}, "", ""},
      PropertyDefinition{"light", PropertyValueTypes::String{}, "", ""},
    }};

  SECTION("a property typed as a color in the entity definition")
  {
    CHECK(isColorProperty(&entityDefinition, "tint"));
    CHECK_FALSE(isColorProperty(&entityDefinition, "light"));
  }

  SECTION("a property named like a color, which many games don't type")
  {
    CHECK(isColorProperty(&entityDefinition, "color"));
    CHECK(isColorProperty(&entityDefinition, "_color"));
    CHECK(isColorProperty(&entityDefinition, "_sunlight_color"));
    CHECK(isColorProperty(&entityDefinition, "_colour"));
    CHECK(isColorProperty(&entityDefinition, "_sun2_color2"));
  }

  SECTION("a property which is neither")
  {
    CHECK_FALSE(isColorProperty(&entityDefinition, "origin"));
    CHECK_FALSE(isColorProperty(&entityDefinition, "classname"));
  }

  SECTION("an entity with no definition is judged by the name alone")
  {
    CHECK(isColorProperty(nullptr, "_color"));
    CHECK_FALSE(isColorProperty(nullptr, "origin"));
  }
}

TEST_CASE("EntityColorPropertyValue")
{
  SECTION("parseEntityColorPropertyValue")
  {
    const auto entityDefinition = EntityDefinition{
      "some_entity",
      Color{},
      "",
      {
        PropertyDefinition{"colorStr", PropertyValueTypes::String{}, "", ""},
        PropertyDefinition{"color1", PropertyValueTypes::Color<RgbF>{}, "", ""},
        PropertyDefinition{"color255", PropertyValueTypes::Color<RgbB>{}, "", ""},
        PropertyDefinition{"colorAny", PropertyValueTypes::Color<Rgb>{}, "", ""},
      }};

    using T = std::tuple<
      std::optional<EntityDefinition>,
      std::string,
      std::string,
      Result<EntityColorPropertyValue>>;

    const auto [definition, propertyKey, propertyValue, expectedResult] =
      GENERATE_COPY(values<T>({
        {std::nullopt,
         "colorStr",
         "0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}}},
        {std::nullopt,
         "colorStr",
         "0 0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}}},
        {entityDefinition,
         "colorStr",
         "0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}}},
        {entityDefinition,
         "colorStr",
         "0 0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}}},
        {entityDefinition,
         "colorAny",
         "0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}}},
        {entityDefinition,
         "colorAny",
         "0 0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}}},
        {entityDefinition,
         "color1",
         "0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}}},
        {entityDefinition,
         "color1",
         "0 0 0 0",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}}},
        {entityDefinition,
         "color255",
         "0 0 0",
         EntityColorPropertyValue{RgbB{0, 0, 0}, {}}},
        {entityDefinition,
         "color255",
         "0 0 0 0",
         EntityColorPropertyValue{RgbB{0, 0, 0}, {0.0f}}},
      }));

    CAPTURE(definition, propertyKey, propertyValue);

    CHECK(
      parseEntityColorPropertyValue(
        definition ? &*definition : nullptr, propertyKey, propertyValue)
      == expectedResult);
  }

  SECTION("entityColorPropertyToString")
  {
    const auto entityDefinition = EntityDefinition{
      "some_entity",
      Color{},
      "",
      {
        PropertyDefinition{"colorStr", PropertyValueTypes::String{}, "", ""},
        PropertyDefinition{"color1", PropertyValueTypes::Color<RgbF>{}, "", ""},
        PropertyDefinition{"color255", PropertyValueTypes::Color<RgbB>{}, "", ""},
        PropertyDefinition{"colorAny", PropertyValueTypes::Color<Rgb>{}, "", ""},
      }};

    using T = std::tuple<
      std::optional<EntityDefinition>,
      std::string,
      EntityColorPropertyValue,
      Result<std::string>>;

    const auto [definition, propertyKey, colorValue, expectedResult] =
      GENERATE_COPY(values<T>({
        {std::nullopt,
         "colorStr",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}},
         "0 0 0"},
        {std::nullopt,
         "colorStr",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}},
         "0 0 0 0"},
        {entityDefinition,
         "colorStr",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}},
         "0 0 0"},
        {entityDefinition,
         "colorStr",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}},
         "0 0 0 0"},
        {entityDefinition,
         "colorAny",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}},
         "0 0 0"},
        {entityDefinition,
         "colorAny",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}},
         "0 0 0 0"},
        {entityDefinition,
         "color1",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {}},
         "0 0 0"},
        {entityDefinition,
         "color1",
         EntityColorPropertyValue{RgbF{0.0f, 0.0f, 0.0f}, {0.0f}},
         "0 0 0 0"},
        {entityDefinition,
         "color255",
         EntityColorPropertyValue{RgbB{0, 0, 0}, {}},
         "0 0 0"},
        {entityDefinition,
         "color255",
         EntityColorPropertyValue{RgbB{0, 0, 0}, {0.0f}},
         "0 0 0 0"},
      }));

    CAPTURE(definition, propertyKey, colorValue);

    CHECK(
      entityColorPropertyToString(
        definition ? &*definition : nullptr, propertyKey, colorValue)
      == expectedResult);
  }
}

} // namespace tb::mdl
