// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_PRICING_HPP
#define ORDER_DISPATCH_PRICING_HPP

#include "order.hpp"
#include "routing.hpp"
#include "warehouse.hpp"

#include <cstdint>

namespace od {

// 费用构成与折扣。
struct PriceQuote {
  std::uint32_t baseFee{0};
  std::uint32_t distanceFee{0};
  std::uint32_t weightFee{0};
  std::uint32_t volumeFee{0};
  std::uint32_t coldFee{0};
  std::uint32_t fragileFee{0};
  std::uint32_t hazmatFee{0};
  std::uint32_t oversizeFee{0};
  std::uint32_t remoteFee{0};
  std::uint32_t surcharge{0};     // 上述各项之和
  std::uint32_t memberDiscount{0};
  std::uint32_t couponDiscount{0};
  std::uint32_t loyaltyDiscount{0};
  std::uint32_t promoDiscount{0};
  std::uint32_t totalDiscount{0};
  std::uint32_t finalFee{0};      // subtotal + surcharge - discount
  bool priceExceedsBudget{false};
};

// 计算完整费用与折扣（大量分档 + 叠加折扣分支）。
PriceQuote quotePrice(const Order &order, const RoutePlan &route,
                      const WarehousePlan &warehouse);

} // namespace od

#endif // ORDER_DISPATCH_PRICING_HPP
