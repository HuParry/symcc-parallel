// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_ROUTING_HPP
#define ORDER_DISPATCH_ROUTING_HPP

#include "order.hpp"
#include "warehouse.hpp"

#include <cstdint>

namespace od {

// 路由/配送可行性判定结果。
struct RoutePlan {
  bool feasible{true};
  const char *infeasibleReason{nullptr};

  // 配送代价要素。
  std::uint32_t distance{0};       // 分区距离(绝对差放大)
  std::uint32_t stops{1};          // 站点数
  std::uint32_t travelMinutes{0};  // 预估在途时间(分钟)
  bool coldChain{false};           // 是否需要冷链车
  bool hazmat{false};              // 是否需要危化车辆
  bool requiresLiftGate{false};
  bool requiresWhiteGlove{false};
  bool expressWindow{false};       // 是否落在急送窗口内
};

// 根据订单头 + 仓库计划做路由与服务可行性判定（含大量连锁分支）。
RoutePlan planRoute(const Order &order, const WarehousePlan &warehouse);

} // namespace od

#endif // ORDER_DISPATCH_ROUTING_HPP
