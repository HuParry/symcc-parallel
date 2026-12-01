// SPDX-License-Identifier: GPL-3.0-or-later
#include "customer.hpp"

namespace od {

CustomerCheck verifyCustomer(const Order &order, const WarehousePlan &warehouse,
                             const PriceQuote &quote) {
  CustomerCheck c;
  const auto &h = order.header;
  const auto &t = warehouse.totals;

  // 年龄限制商品（酒精/烟草）需要成年验证。
  if (t.ageRestrictedUnits > 0) {
    // 会员等级 0 且无验证标志 → 不通过。
    if (h.memberTier == 0 && !(h.promoFlags & 32u)) {
      c.ageVerified = false;
      c.verified = false;
      c.failReason = "age-verification-required";
    }
  }

  // 处方药需要处方校验。
  if (t.prescriptionUnits > 0) {
    if ((h.flags1 & 32u) == 0 && !(h.promoFlags & 64u)) {
      c.prescriptionVerified = false;
      c.verified = false;
      c.failReason = "prescription-required";
    }
  }

  // 信用校验：低信用 + 高金额。
  if (h.creditScore < 30 && quote.finalFee > 500) {
    c.creditOk = false;
    c.verified = false;
    c.failReason = "credit-insufficient";
  }

  // 欺诈风控：客户哈希 + 退货历史（用位掩码判定稀有哈希，避免取模）。
  const std::uint32_t hashTail = h.customerHash & 0xFFFFu;
  if ((hashTail & 0x3FFu) == 0x3FFu && h.priorReturns >= 200) {
    c.fraudSuspect = true;
    c.verified = false;
    c.failReason = "fraud-suspect";
  } else if (h.priorReturns >= 250 && quote.finalFee > 1000) {
    c.fraudSuspect = true;
    c.verified = false;
    c.failReason = "return-abuse-suspect";
  }

  // 货到付款（COD）限制。
  if (h.payment == static_cast<std::uint8_t>(Payment::Cod)) {
    if (h.creditScore < 50)
      c.codAllowed = false;
    else if (quote.finalFee > 800)
      c.codAllowed = false;
    if (!c.codAllowed) {
      c.verified = false;
      c.failReason = "cod-not-allowed";
    }
  }

  // 地址可达性。
  if (h.addressTier == static_cast<std::uint8_t>(AddressTier::PoBox)) {
    if (t.oversizedUnits > 0 || (h.flags2 & 8u)) {
      c.addressDeliverable = false;
      c.verified = false;
      c.failReason = "po-box-undeliverable";
    }
  } else if (h.addressTier == static_cast<std::uint8_t>(AddressTier::Island) &&
             t.coldUnits > 0 && h.service == Service::Express) {
    c.addressDeliverable = false;
    c.verified = false;
    c.failReason = "island-cold-express";
  }

  return c;
}

} // namespace od
