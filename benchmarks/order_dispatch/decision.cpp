// SPDX-License-Identifier: GPL-3.0-or-later
#include "decision.hpp"

namespace od {

Decision makeDecision(const Order &order, const RoutePlan &route,
                      const PriceQuote &quote, const CustomerCheck &customer,
                      const WarehousePlan &warehouse) {
  Decision d;
  const auto &h = order.header;

  // 路由不可行 → 直接拒绝。
  if (!route.feasible) {
    d.outcome = Outcome::Rejected;
    d.reason = route.infeasibleReason;
    return d;
  }

  // 风控/校验不通过 → 直接拒绝。
  if (!customer.verified) {
    d.outcome = Outcome::Rejected;
    d.reason = customer.failReason;
    return d;
  }

  // 重量/体积超限 → 拒绝（超出承运能力）。
  if (warehouse.totals.weight > h.weightLimit) {
    d.outcome = Outcome::Rejected;
    d.reason = "weight-limit-exceeded";
    return d;
  }
  if (warehouse.totals.volume > h.volumeLimit) {
    d.outcome = Outcome::Rejected;
    d.reason = "volume-limit-exceeded";
    return d;
  }

  // 仓库溢出 → 挂起（人工复核）。
  if (warehouse.overflow) {
    d.outcome = Outcome::Hold;
    d.reason = "warehouse-overflow";
    return d;
  }

  // 预算不足。
  if (quote.priceExceedsBudget) {
    // 会员 + 轻微超支 → 挂起（可协商）。
    if (h.memberTier >= 2 && quote.finalFee - h.budget <= 40) {
      d.outcome = Outcome::Hold;
      d.reason = "budget-overrun-negotiable";
      return d;
    }
    d.outcome = Outcome::Rejected;
    d.reason = "over-budget";
    return d;
  }

  // 危化品单 → 挂起（需人工放行）。
  if (warehouse.totals.dangerousUnits > 0) {
    d.outcome = Outcome::Hold;
    d.reason = "hazmat-review";
    return d;
  }

  // 序列化商品需要签收确认 → 挂起。
  if (warehouse.totals.serializedUnits > 0 && !(h.flags1 & 128u)) {
    d.outcome = Outcome::Hold;
    d.reason = "serialized-signature-required";
    return d;
  }

  // 欺诈嫌疑 → 挂起（进一步核实）。
  if (customer.fraudSuspect) {
    d.outcome = Outcome::Hold;
    d.reason = "fraud-review";
    return d;
  }

  // 全部通过 → 批准。
  d.outcome = Outcome::Approved;
  d.reason = "approved";
  return d;
}

} // namespace od
