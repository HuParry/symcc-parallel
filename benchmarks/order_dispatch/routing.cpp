// SPDX-License-Identifier: GPL-3.0-or-later
#include "routing.hpp"

namespace od {

RoutePlan planRoute(const Order &order, const WarehousePlan &warehouse) {
  RoutePlan r;
  const auto &h = order.header;

  // 距离 = 分区差绝对值放大（同城 0，跨区递增）。
  const int zoneDelta = static_cast<int>(h.destZone) - static_cast<int>(h.originZone);
  r.distance = static_cast<std::uint32_t>(zoneDelta < 0 ? -zoneDelta : zoneDelta) * 15;

  // 站点数：多站标志 + 异地仓数量。
  r.stops = 1;
  if (h.flags2 & 1u)
    r.stops += 1 + (h.routeHints & 3u);
  if (!warehouse.singleWarehouse)
    r.stops += warehouse.distinctWarehouses - 1;

  // 在途时间 = 距离 + 站点停靠 + 分区/时段修正。
  r.travelMinutes = r.distance + r.stops * 8;
  if (h.timeSlot >= 20)
    r.travelMinutes += 15; // 晚高峰
  if (h.addressTier >= 4)
    r.travelMinutes += 20; // 偏远/岛屿/山区

  r.coldChain = warehouse.totals.coldUnits > 0 || (h.flags1 & 2u);
  r.hazmat = warehouse.totals.hazardousUnits > 0;
  r.requiresLiftGate = (h.flags2 & 16u) || warehouse.totals.oversizedUnits > 0;
  r.requiresWhiteGlove = (h.flags2 & 8u) != 0;

  // 服务类型相关的可行性约束（连锁判定）。
  const std::uint32_t deadline = h.deadlineMinutes;
  const std::uint32_t slotStart = h.timeSlot * 30;

  switch (h.service) {
  case Service::Express:
    // 急送：必须在窗口内，且距离有限。
    if (h.timeSlot > 20) {
      r.feasible = false;
      r.infeasibleReason = "express-window-closed";
    } else if (r.distance > 180) {
      r.feasible = false;
      r.infeasibleReason = "express-distance-exceeded";
    } else if (r.coldChain && h.timeSlot > 12) {
      r.feasible = false;
      r.infeasibleReason = "express-cold-chain-closed";
    } else {
      r.expressWindow = true;
    }
    break;

  case Service::SameDay:
    // 当日达：要求极早下单 + 极近。
    if (deadline == 0 || slotStart + r.travelMinutes > deadline) {
      r.feasible = false;
      r.infeasibleReason = "same-day-deadline-missed";
    } else if (r.distance > 90) {
      r.feasible = false;
      r.infeasibleReason = "same-day-out-of-range";
    } else if (r.hazmat) {
      r.feasible = false;
      r.infeasibleReason = "same-day-hazmat-forbidden";
    }
    break;

  case Service::Scheduled:
    // 预约配送：时段必须合法且非周末冲突。
    if (h.timeSlot >= 28) {
      r.feasible = false;
      r.infeasibleReason = "scheduled-slot-invalid";
    } else if ((h.flags2 & 4u) && h.timeSlot < 8) {
      r.feasible = false;
      r.infeasibleReason = "scheduled-weekend-slot";
    }
    break;

  case Service::Pickup:
    // 自提：仅同城 + 单仓。
    if (r.distance > 0) {
      r.feasible = false;
      r.infeasibleReason = "pickup-not-local";
    } else if (!warehouse.singleWarehouse) {
      r.feasible = false;
      r.infeasibleReason = "pickup-multi-warehouse";
    }
    break;

  case Service::Freight:
  case Service::Bulk:
    // 货运/大宗：必须尾板 + 允许超规。
    if (warehouse.totals.oversizedUnits == 0 && !(h.flags2 & 16u)) {
      r.feasible = false;
      r.infeasibleReason = "freight-no-oversized";
    } else if (r.hazmat && h.addressTier >= 5) {
      r.feasible = false;
      r.infeasibleReason = "freight-hazmat-remote";
    }
    break;

  case Service::Subscription:
    // 订阅：要求可退 + 会员。
    if (h.memberTier < 3) {
      r.feasible = false;
      r.infeasibleReason = "subscription-tier-required";
    }
    break;

  case Service::Standard:
  default:
    // 标准配送：冷链在高温时段受限。
    if (r.coldChain && h.timeSlot > 16) {
      r.feasible = false;
      r.infeasibleReason = "standard-cold-chain-window";
    }
    break;
  }

  // 跨服务通用约束。
  if (r.feasible) {
    if (r.requiresWhiteGlove && h.addressTier >= 6) {
      r.feasible = false;
      r.infeasibleReason = "white-glove-not-available";
    } else if ((h.flags2 & 128u) && h.addressTier == 7) {
      // 邮政信箱地址不允许白手套/大件。
      r.feasible = false;
      r.infeasibleReason = "po-box-not-deliverable";
    } else if (r.hazmat && r.coldChain) {
      // 危化 + 冷链不可同车（需要拆分）。
      r.feasible = false;
      r.infeasibleReason = "hazmat-cold-incompatible";
    }
  }

  // 埋点 F（深）：预约 + 周末 + 偏远 + 晚时段 + 特定路由模式组合触发空写。
  if (h.service == Service::Scheduled && (h.flags2 & 4u) && h.addressTier >= 5 &&
      h.timeSlot >= 20 && h.routeMode == 3u) {
    crashNullWrite(5);
  }

  return r;
}

} // namespace od
