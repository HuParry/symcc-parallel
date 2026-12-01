// SPDX-License-Identifier: GPL-3.0-or-later
#include "pricing.hpp"

namespace od {

PriceQuote quotePrice(const Order &order, const RoutePlan &route,
                      const WarehousePlan &warehouse) {
  PriceQuote q;
  const auto &h = order.header;
  const auto &t = warehouse.totals;

  // 基础费：按服务类型。
  switch (h.service) {
  case Service::Express: q.baseFee = 120; break;
  case Service::SameDay: q.baseFee = 200; break;
  case Service::Scheduled: q.baseFee = 80; break;
  case Service::Pickup: q.baseFee = 0; break;
  case Service::Freight: q.baseFee = 300; break;
  case Service::Bulk: q.baseFee = 250; break;
  case Service::Subscription: q.baseFee = 60; break;
  case Service::Standard:
  default: q.baseFee = 40; break;
  }

  // 距离费（分档）。
  if (route.distance <= 15)
    q.distanceFee = 0;
  else if (route.distance <= 60)
    q.distanceFee = 12 + route.distance;
  else if (route.distance <= 150)
    q.distanceFee = 72 + route.distance * 2;
  else
    q.distanceFee = 372 + route.distance * 3;

  // 重量费（分档，仅用加减乘，避免除法）。
  if (t.weight <= 50)
    q.weightFee = 0;
  else if (t.weight <= 200)
    q.weightFee = 50 + (t.weight - 50);
  else if (t.weight <= 1000)
    q.weightFee = 200 + (t.weight - 200) * 2;
  else
    q.weightFee = 1800 + (t.weight - 1000) * 3;

  // 体积费（分档，仅用加减乘，避免除法）。
  if (t.volume <= 5000)
    q.volumeFee = 0;
  else if (t.volume <= 20000)
    q.volumeFee = 100 + (t.volume - 5000) * 2;
  else
    q.volumeFee = 30100 + (t.volume - 20000) * 3;

  // 各类附加费。
  if (t.coldUnits > 0)
    q.coldFee = 25 + t.coldUnits * 8;
  if (t.fragileUnits > 0)
    q.fragileFee = 10 + t.fragileUnits * 6;
  if (t.hazardousUnits > 0)
    q.hazmatFee = 60 + t.hazardousUnits * 30;
  if (t.oversizedUnits > 0)
    q.oversizeFee = 40 + t.oversizedUnits * 20;
  if (t.remoteUnits > 0)
    q.remoteFee = 15 + t.remoteUnits * 5;
  if (warehouse.crossDock)
    q.remoteFee += 30;

  q.surcharge = q.baseFee + q.distanceFee + q.weightFee + q.volumeFee +
                q.coldFee + q.fragileFee + q.hazmatFee + q.oversizeFee +
                q.remoteFee;

  // 会员折扣（固定金额分档，避免整数除法）。
  switch (h.memberTier) {
  case 7: q.memberDiscount = 60; break;
  case 6: q.memberDiscount = 48; break;
  case 5: q.memberDiscount = 40; break;
  case 4: q.memberDiscount = 32; break;
  case 3: q.memberDiscount = 20; break;
  case 2: q.memberDiscount = 12; break;
  case 1: q.memberDiscount = 5; break;
  default: q.memberDiscount = 0; break;
  }

  // 优惠券（固定金额 + 满减条件，避免整数除法）。
  if (t.subtotal >= 300) {
    switch (h.couponIndex) {
    case 0: q.couponDiscount = 10; break;
    case 1: q.couponDiscount = 20; break;
    case 2: q.couponDiscount = 50; break;
    case 3: q.couponDiscount = 100; break;
    case 4: q.couponDiscount = 150; break;
    case 5: q.couponDiscount = 80; break;
    default: q.couponDiscount = 0; break;
    }
  }

  // 积分抵扣（阈值分档，避免除法）。
  if (h.loyaltyPoints >= 200)
    q.loyaltyDiscount = 20;
  else if (h.loyaltyPoints >= 100)
    q.loyaltyDiscount = 5;
  else
    q.loyaltyDiscount = 0;

  // 促销标志（固定金额）。
  if (h.promoFlags & 1u)
    q.promoDiscount += 25;
  if (h.promoFlags & 2u)
    q.promoDiscount += 15;
  if (h.promoFlags & 4u && t.subtotal >= 800)
    q.promoDiscount += 80;
  if (h.promoFlags & 8u && h.memberTier >= 4)
    q.promoDiscount += 40;

  q.totalDiscount = q.memberDiscount + q.couponDiscount +
                    q.loyaltyDiscount + q.promoDiscount;

  // 折扣封顶：不超过附加费本身。
  if (q.totalDiscount > q.surcharge)
    q.totalDiscount = q.surcharge;

  q.finalFee = t.subtotal + q.surcharge - q.totalDiscount;
  q.priceExceedsBudget = q.finalFee > h.budget;

  // 埋点 E（深）：货运 + 高会员 + 大额 + 特定券码组合触发空写崩溃。
  if (h.service == Service::Freight && h.memberTier >= 5 &&
      t.subtotal >= 2000 && h.couponIndex == 3) {
    crashNullWrite(4);
  }

  return q;
}

} // namespace od
