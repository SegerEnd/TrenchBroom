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

#include "mdl/RoofSkeleton.h"

#include "kd/contracts.h"
#include "kd/result.h"

#include "vm/mat.h"
#include "vm/vec.h"

#include <cmath>
#include <numeric>
#include <optional>

namespace tb::mdl
{
namespace
{

constexpr auto Epsilon = 1e-7;

double cross(const vm::vec2d& lhs, const vm::vec2d& rhs)
{
  return lhs.x() * rhs.y() - lhs.y() * rhs.x();
}

/** At time t, a wall lies on the line normal * x = offset + speed * t. */
struct Wall
{
  vm::vec2d direction;
  vm::vec2d normal;
  double offset;
  double speed;
};

/** A corner between two walls of the moving outline. */
struct Corner
{
  size_t left;
  size_t right;
  vm::vec2d origin;
  double born;
  // Nothing if the walls face each other and have met: the corner is the tip of a spike
  std::optional<vm::vec2d> velocity;
  size_t prev = 0;
  size_t next = 0;
  double linked = 0.0; // since when this corner has been next to the next one
  bool alive = true;

  vm::vec2d at(const double time) const
  {
    return velocity ? origin + *velocity * (time - born) : origin;
  }

  vm::vec3d corner(const double time) const { return vm::vec3d{at(time), time}; }
};

/** A corner reaches a point: if wallStart is set, on the wall after that corner. */
struct Event
{
  double time;
  size_t corner;
  vm::vec2d point;
  std::optional<size_t> wallStart;
};

class Skeleton
{
private:
  std::vector<Wall> m_walls;
  std::vector<Corner> m_corners;
  std::vector<RoofBand> m_bands;
  double m_time = 0.0;

public:
  Skeleton(
    const std::vector<std::vector<vm::vec2d>>& loops, const std::vector<double>& speeds)
  {
    for (const auto& loop : loops)
    {
      const auto first = m_walls.size();
      const auto count = loop.size();
      for (size_t i = 0; i < count; ++i)
      {
        const auto direction = vm::normalize(loop[(i + 1) % count] - loop[i]);
        const auto normal = vm::vec2d{-direction.y(), direction.x()};
        const auto speed = speeds.empty() ? 1.0 : speeds[m_walls.size()];
        m_walls.push_back({direction, normal, vm::dot(normal, loop[i]), speed});
      }
      for (size_t i = 0; i < count; ++i)
      {
        auto& corner =
          m_corners[addCorner(first + (i + count - 1) % count, first + i, loop[i])];
        corner.prev = first + (i + count - 1) % count;
        corner.next = first + (i + 1) % count;
      }
    }
  }

  Result<std::vector<RoofBand>> run() &&
  {
    // every event removes a corner or splits a wall, so this is a generous limit
    for (size_t i = 0, limit = 4 * m_corners.size() * m_corners.size() + 64; i < limit;
         ++i)
    {
      if (const auto event = nextEvent())
      {
        handle(*event);
      }
      else
      {
        for (size_t c = 0; c < m_corners.size(); ++c)
        {
          endLoop(c);
        }
        return std::move(m_bands);
      }
    }
    return Error{"Failed to compute the roof"};
  }

private:
  size_t addCorner(const size_t left, const size_t right, const vm::vec2d& point)
  {
    const auto& l = m_walls[left];
    const auto& r = m_walls[right];
    auto velocity = std::optional<vm::vec2d>{};
    if (const auto det = cross(l.normal, r.normal); std::abs(det) > Epsilon)
    {
      // moves so that it stays on both walls
      velocity = vm::vec2d{
        (l.speed * r.normal.y() - r.speed * l.normal.y()) / det,
        (r.speed * l.normal.x() - l.speed * r.normal.x()) / det};
    }
    else if (vm::dot(l.normal, r.normal) > 0.0 && l.speed == r.speed)
    {
      // the walls lie on one line and move together
      velocity = l.normal * l.speed;
    }
    m_corners.push_back({left, right, point, m_time, velocity});
    m_corners.back().linked = m_time;
    return m_corners.size() - 1;
  }

  void link(const size_t from, const size_t to)
  {
    m_corners[from].next = to;
    m_corners[to].prev = from;
    m_corners[from].linked = m_time;
  }

  /** Ends the band that the wall between the corner and the next one has swept so far. */
  void closeBand(const size_t c)
  {
    const auto& from = m_corners[c];
    const auto& to = m_corners[from.next];
    if (m_time > from.linked + Epsilon)
    {
      m_bands.push_back(
        {from.right,
         {from.corner(from.linked),
          to.corner(from.linked),
          to.corner(m_time),
          from.corner(m_time)}});
    }
    m_corners[c].linked = m_time;
  }

  void kill(const size_t c)
  {
    if (m_corners[c].alive)
    {
      closeBand(m_corners[c].prev);
      closeBand(c);
      m_corners[c].alive = false;
    }
  }

  void endLoop(const size_t c)
  {
    for (auto i = c; m_corners[i].alive; i = m_corners[i].next)
    {
      kill(i);
    }
  }

  double area(const size_t c) const
  {
    auto result = 0.0;
    auto i = c;
    do
    {
      result += cross(m_corners[i].at(m_time), m_corners[m_corners[i].next].at(m_time));
      i = m_corners[i].next;
    } while (i != c);
    return result / 2.0;
  }

  /** Where and when the three walls meet, if they ever do. */
  std::optional<vm::vec3d> meet(const size_t i, const size_t j, const size_t k) const
  {
    const auto& a = m_walls[i];
    const auto& b = m_walls[j];
    const auto& c = m_walls[k];
    const auto m = vm::mat<double, 3, 3>{
      a.normal.x(),
      a.normal.y(),
      -a.speed,
      b.normal.x(),
      b.normal.y(),
      -b.speed,
      c.normal.x(),
      c.normal.y(),
      -c.speed};
    return std::abs(vm::compute_determinant(m)) > 1e-9
             ? vm::lup_solve(m, vm::vec3d{a.offset, b.offset, c.offset})
             : std::nullopt;
  }

  std::optional<Event> nextEvent() const
  {
    auto result = std::optional<Event>{};
    const auto consider = [&](const Event& event) {
      if (
        event.time > m_time - Epsilon && (!result || event.time < result->time - Epsilon))
      {
        result = event;
      }
    };

    for (size_t c = 0; c < m_corners.size(); ++c)
    {
      const auto& corner = m_corners[c];
      if (!corner.alive)
      {
        continue;
      }

      // the wall to the next corner shrinks at a constant rate until it is gone
      const auto& next = m_corners[corner.next];
      if (next.next != c)
      {
        const auto& direction = m_walls[corner.right].direction;
        const auto rate = vm::dot(
          next.velocity.value_or(vm::vec2d{}) - corner.velocity.value_or(vm::vec2d{}),
          direction);
        if (rate < -1e-12)
        {
          const auto length = vm::dot(next.at(m_time) - corner.at(m_time), direction);
          const auto time = m_time - length / rate;
          if (vm::distance(corner.at(time), next.at(time)) < 1e-5)
          {
            consider({time, c, corner.at(time), std::nullopt});
          }
        }
      }

      // a reflex corner can hit a wall on the other side
      if (
        corner.velocity
        && cross(m_walls[corner.left].direction, m_walls[corner.right].direction)
             < -Epsilon)
      {
        for (size_t s = 0; s < m_corners.size(); ++s)
        {
          const auto& start = m_corners[s];
          if (
            !start.alive || s == c || start.next == c || start.right == corner.left
            || start.right == corner.right)
          {
            continue;
          }
          if (const auto hit = meet(corner.left, corner.right, start.right))
          {
            const auto time = hit->z();
            const auto point = hit->xy();
            const auto a = start.at(time);
            const auto ab = m_corners[start.next].at(time) - a;
            const auto length2 = vm::dot(ab, ab);
            const auto along =
              length2 > Epsilon ? vm::dot(point - a, ab) / length2 : -1.0;
            if (
              along > -1e-9 && along < 1.0 + 1e-9
              && vm::distance(corner.at(time), point) < 1e-5)
            {
              consider({time, c, point, s});
            }
          }
        }
      }
    }
    return result;
  }

  void handle(const Event& event)
  {
    m_time = event.time;
    const auto c = event.corner;
    const auto prev = m_corners[c].prev;

    if (!event.wallStart)
    {
      // the wall between c and next is gone, so their other walls meet
      const auto next = m_corners[c].next;
      const auto after = m_corners[next].next;
      kill(c);
      kill(next);
      if (after == prev && m_corners[prev].prev == next)
      {
        kill(prev); // a triangle closes
        return;
      }
      const auto n = addCorner(m_corners[c].left, m_corners[next].right, event.point);
      link(prev, n);
      link(n, after);
      resolve(n);
    }
    else
    {
      // c splits the wall after s in two
      const auto s = *event.wallStart;
      const auto sNext = m_corners[s].next;
      const auto next = m_corners[c].next;
      closeBand(s);
      kill(c);
      const auto a = addCorner(m_corners[c].left, m_corners[s].right, event.point);
      const auto b = addCorner(m_corners[s].right, m_corners[c].right, event.point);
      link(prev, a);
      link(a, sNext);
      link(s, b);
      link(b, next);
      resolve(a);
      resolve(b);
    }
  }

  /**
   * Ends a loop without area. If two opposite walls have met at a new corner, the part of
   * the floor plan between them has ended in a ridge: pulls the corner back to the nearer
   * neighbour, so that the rest of the loop goes on.
   */
  void resolve(size_t c)
  {
    while (m_corners[c].alive)
    {
      if (std::abs(area(c)) < 1e-6)
      {
        endLoop(c);
        return;
      }
      if (m_corners[c].velocity)
      {
        return;
      }

      const auto prev = m_corners[c].prev;
      const auto next = m_corners[c].next;
      const auto point = m_corners[c].at(m_time);
      const auto prevPoint = m_corners[prev].at(m_time);
      const auto nextPoint = m_corners[next].at(m_time);
      const auto toPrev = vm::distance(prevPoint, point);
      const auto toNext = vm::distance(nextPoint, point);
      kill(c);
      if (toNext <= toPrev + 1e-7)
      {
        kill(next);
        const auto after = m_corners[next].next;
        if (toPrev - toNext < 1e-7)
        {
          kill(prev);
          const auto before = m_corners[prev].prev;
          c = addCorner(m_corners[prev].left, m_corners[next].right, nextPoint);
          link(before, c);
          link(c, after);
        }
        else
        {
          const auto n = addCorner(m_corners[c].left, m_corners[next].right, nextPoint);
          link(prev, n);
          link(n, after);
          c = n;
        }
      }
      else
      {
        kill(prev);
        const auto before = m_corners[prev].prev;
        const auto n = addCorner(m_corners[prev].left, m_corners[c].right, prevPoint);
        link(before, n);
        link(n, next);
        c = n;
      }
    }
  }
};

double area(const std::vector<vm::vec3d>& polygon)
{
  auto result = 0.0;
  for (size_t i = 0; i < polygon.size(); ++i)
  {
    result += cross(polygon[i].xy(), polygon[(i + 1) % polygon.size()].xy());
  }
  return result / 2.0;
}

} // namespace

Result<std::vector<RoofBand>> computeRoofBands(
  const std::vector<std::vector<vm::vec2d>>& loops, const std::vector<double>& speeds)
{
  contract_pre(
    speeds.empty()
    || speeds.size()
         == std::accumulate(
           loops.begin(), loops.end(), size_t(0), [](const auto count, const auto& loop) {
             return count + loop.size();
           }));

  return Skeleton{loops, speeds}.run() | kdl::transform([](auto bands) {
           // the bands of walls that don't move have no area
           std::erase_if(
             bands, [](const auto& band) { return area(band.corners) < 1e-6; });
           return bands;
         });
}

} // namespace tb::mdl
