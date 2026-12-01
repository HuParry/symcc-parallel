// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_DECISION_HPP
#define ORDER_DISPATCH_DECISION_HPP

#include "customer.hpp"
#include "order.hpp"
#include "pricing.hpp"
#include "routing.hpp"
#include "warehouse.hpp"

namespace od {

enum class Outcome {
  Approved,
  Hold,     // 需要人工复核（可放行但有条件）
  Rejected, // 直接拒绝
};

struct Decision {
  Outcome outcome{Outcome::Rejected};
  const char *reason{nullptr};
};

// 汇总所有模块结果，输出最终审批结论。
Decision makeDecision(const Order &order, const RoutePlan &route,
                      const PriceQuote &quote, const CustomerCheck &customer,
                      const WarehousePlan &warehouse);

} // namespace od

#endif // ORDER_DISPATCH_DECISION_HPP
