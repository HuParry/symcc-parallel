// SPDX-License-Identifier: GPL-3.0-or-later
#include "payment.hpp"

namespace od {

PaymentPlan processPayment(const Order &order, const PriceQuote &quote,
                           const CustomerCheck &customer) {
  PaymentPlan plan;
  const auto &h = order.header;

  // 埋点 B（浅-中）：托管支付 + 0 分期 组合触发空写崩溃。
  if (h.payment == 7u && h.installments == 0u) {
    crashNullWrite(1);
  }

  // 支付方式处理（多分支）。
  switch (h.payment) {
  case 0: // 卡
    plan.processingFee = 10;
    break;
  case 1: // 钱包
    plan.processingFee = 5;
    break;
  case 2: // 货到付款
    if (quote.finalFee > 800) {
      plan.approved = false;
      plan.failReason = "cod-too-large";
    } else {
      plan.processingFee = 15;
    }
    break;
  case 3: // 赊账（依赖信用）
    if (h.creditScore < 60) {
      plan.approved = false;
      plan.failReason = "invoice-credit-low";
    } else {
      plan.processingFee = 20;
    }
    break;
  case 4: // 积分
    if (h.loyaltyPoints < 100) {
      plan.approved = false;
      plan.failReason = "points-insufficient";
    }
    break;
  case 5: // 礼品卡
    plan.processingFee = 8;
    break;
  case 6: // 拆分支付
    plan.processingFee = 25;
    break;
  case 7: // 托管
    plan.processingFee = 30;
    break;
  default:
    plan.approved = false;
    plan.failReason = "payment-unknown";
    break;
  }

  // 分期校验（多分支）。
  if (h.installments > 0) {
    if (h.installments > 12) {
      plan.approved = false;
      plan.failReason = "installments-too-many";
    } else if (h.installments > 6 && h.creditScore < 50) {
      plan.approved = false;
      plan.failReason = "installments-credit-low";
    } else {
      plan.processingFee += static_cast<std::uint32_t>(h.installments) * 2;
    }
  }

  // 欺诈联动。
  if (customer.fraudSuspect)
    plan.fraudFlag = true;

  return plan;
}

} // namespace od
