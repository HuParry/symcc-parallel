// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_PAYMENT_HPP
#define ORDER_DISPATCH_PAYMENT_HPP

#include "customer.hpp"
#include "order.hpp"
#include "pricing.hpp"

#include <cstdint>

namespace od {

struct PaymentPlan {
  bool approved{true};
  const char *failReason{nullptr};
  std::uint32_t processingFee{0};
  bool fraudFlag{false};
};

// 支付处理 / 分期 / 欺诈联动。内含一个浅层埋点（见 payment.cpp）。
PaymentPlan processPayment(const Order &order, const PriceQuote &quote,
                           const CustomerCheck &customer);

} // namespace od

#endif // ORDER_DISPATCH_PAYMENT_HPP
