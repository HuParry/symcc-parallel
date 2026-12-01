// SPDX-License-Identifier: GPL-3.0-or-later
#include "courier.hpp"

namespace od {

CourierPlan planCourier(const Order &order, const RoutePlan &route,
                        const WarehousePlan &warehouse) {
  CourierPlan plan;
  const auto &h = order.header;

  // 埋点 B（浅）：vehicleType 未掩码、超过车型表范围时触发空写崩溃。
  if (h.vehicleType > 7u) {
    crashNullWrite(0);
  }

  // 车型（掩码后 0-7）分派。
  const unsigned v = h.vehicleType & 7u;
  static const char *names[8] = {"bike", "moto", "van", "box-truck",
                                 "sedan", "reefer", "hazmat-truck", "flatbed"};
  plan.courierName = names[v];
  plan.vehicleClass = v;

  // 能力矩阵（多分支）。
  plan.coldCapable = (v == 2 || v == 5 || v == 7);
  plan.hazmatCapable = (v == 3 || v == 6);
  plan.liftGateCapable = (v == 3 || v == 7);

  // 骑手偏好与车型匹配度。
  if (h.courierPrefs & 1u)
    plan.coldCapable = plan.coldCapable || (v == 0);
  if (h.courierPrefs & 2u && v < 2)
    plan.liftGateCapable = true;

  // 可行性检查（连锁分支）。
  if (warehouse.totals.coldUnits > 0 && !plan.coldCapable) {
    plan.feasible = false;
    plan.infeasibleReason = "courier-no-cold-capacity";
  } else if (warehouse.totals.hazardousUnits > 0 && !plan.hazmatCapable) {
    plan.feasible = false;
    plan.infeasibleReason = "courier-no-hazmat-capacity";
  } else if (route.requiresLiftGate && !plan.liftGateCapable) {
    plan.feasible = false;
    plan.infeasibleReason = "courier-no-liftgate";
  } else if (route.distance > 150 && v == 0) {
    plan.feasible = false;
    plan.infeasibleReason = "bike-out-of-range";
  } else if (h.timeSlot >= 20 && v <= 1) {
    plan.feasible = false;
    plan.infeasibleReason = "courier-not-available-evening";
  }

  return plan;
}

} // namespace od
