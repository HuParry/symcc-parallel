// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_CUSTOMER_HPP
#define ORDER_DISPATCH_CUSTOMER_HPP

#include "order.hpp"
#include "pricing.hpp"
#include "warehouse.hpp"

#include <cstdint>

namespace od {

// 客户/风控校验结果。
struct CustomerCheck {
  bool verified{true};
  const char *failReason{nullptr};
  bool ageVerified{true};
  bool prescriptionVerified{true};
  bool creditOk{true};
  bool fraudSuspect{false};
  bool codAllowed{true};
  bool addressDeliverable{true};
};

// 会员权益 + 风控 + 年龄/处方 + 地址校验。
CustomerCheck verifyCustomer(const Order &order, const WarehousePlan &warehouse,
                             const PriceQuote &quote);

} // namespace od

#endif // ORDER_DISPATCH_CUSTOMER_HPP
