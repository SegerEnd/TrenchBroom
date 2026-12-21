/*
 Copyright (C) 2026 Jackson Palmer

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

#pragma once

#include <cstdint>
#include <random>

namespace tb::mdl
{

struct Range
{
  double min;
  double max;
};

/**
 * A deterministic random stream based on std::mt19937_64. The engine itself is fully
 * specified by the standard, so its output is portable across standard libraries. The
 * distributions in <random> are not, so we convert the engine's output into doubles
 * ourselves. Draw from named locals only: the evaluation order of function arguments is
 * unspecified.
 */
class RandomStream
{
private:
  std::mt19937_64 m_engine;

public:
  explicit RandomStream(const uint64_t seed)
    : m_engine{seed}
  {
  }

  /**
   * Returns the next value in [0, 1). The upper 53 bits of the engine's output fit into
   * the mantissa of a double, and dividing by a power of two is exact, so the result
   * does not depend on the platform.
   */
  double next() { return double(m_engine() >> 11) / double(uint64_t{1} << 53); }

  /** Returns the next value in [min, max). */
  double next(const double min, const double max) { return min + next() * (max - min); }

  /** Returns the next value in the given range. */
  double next(const Range& range) { return next(range.min, range.max); }
};

} // namespace tb::mdl
