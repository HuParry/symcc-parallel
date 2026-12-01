// SPDX-License-Identifier: GPL-3.0-or-later
#include "compliance.hpp"

namespace od {

CompliancePlan checkCompliance(const Order &order, const WarehousePlan &warehouse) {
  CompliancePlan plan;
  const auto &h = order.header;
  const auto &t = warehouse.totals;

  // 埋点 D（中）：无危化等级 + 特殊关区组合触发空写崩溃。
  if (h.hazardClass == 0u && h.customsRegion == 7u) {
    crashNullWrite(3);
  }

  // 危化申报（多分支）。
  if (t.hazardousUnits > 0) {
    plan.hazmatDeclaration = true;
    if (h.hazardClass == 0) {
      plan.compliant = false;
      plan.violationReason = "hazmat-class-undeclared";
    } else if (h.hazardClass >= 5 && h.customsRegion == 0) {
      plan.compliant = false;
      plan.violationReason = "high-class-no-customs";
    }
  }

  // 关区清关（多分支）。
  if (h.customsRegion != 0 && t.restrictedUnits > 0) {
    plan.customsClearance = true;
    if (h.customsRegion >= 5) {
      plan.compliant = false;
      plan.violationReason = "restricted-remote-customs";
    }
  }

  // 年龄门槛。
  if (t.ageRestrictedUnits > 0)
    plan.ageGate = true;

  // 保价（分档）。
  if (h.insuranceLevel > 0) {
    plan.insuranceRequired = true;
    if (h.insuranceLevel <= 2)
      plan.insuranceFee = 10;
    else if (h.insuranceLevel <= 4)
      plan.insuranceFee = 30;
    else if (h.insuranceLevel <= 6)
      plan.insuranceFee = 60;
    else
      plan.insuranceFee = 100;
  }

  return plan;
}

} // namespace od
