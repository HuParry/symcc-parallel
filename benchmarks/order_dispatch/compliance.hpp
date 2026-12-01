// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_COMPLIANCE_HPP
#define ORDER_DISPATCH_COMPLIANCE_HPP

#include "order.hpp"
#include "warehouse.hpp"

#include <cstdint>

namespace od {

struct CompliancePlan {
  bool compliant{true};
  const char *violationReason{nullptr};
  bool hazmatDeclaration{false};
  bool customsClearance{false};
  bool ageGate{false};
  bool insuranceRequired{false};
  std::uint32_t insuranceFee{0};
};

// 合规检查：危化申报 / 关区 / 年龄门槛 / 保价。内含一个中深埋点。
CompliancePlan checkCompliance(const Order &order, const WarehousePlan &warehouse);

} // namespace od

#endif // ORDER_DISPATCH_COMPLIANCE_HPP
