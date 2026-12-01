// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_ORDER_HPP
#define ORDER_DISPATCH_ORDER_HPP

#include "types.hpp"

#include <cstdint>

namespace od {

// 订单头：从 48 字节头部解析出的字段。
struct OrderHeader {
  Service service{Service::Standard};
  std::uint8_t flags1{0}; // bit0 易碎 bit1 冷链 bit2 危化 bit3 超规 bit4 受限 bit5 礼品 bit6 保价 bit7 签收
  std::uint8_t flags2{0}; // bit0 多站 bit1 晚间 bit2 周末 bit3 白手套 bit4 尾板 bit5 住宅 bit6 商业 bit7 邮政信箱
  std::uint8_t destZone{0};
  std::uint8_t originZone{0};
  std::uint8_t memberTier{0};
  std::uint8_t timeSlot{0};
  std::uint8_t payment{0};
  std::uint16_t budget{0};
  std::uint16_t weightLimit{0};
  std::uint16_t volumeLimit{0};
  std::uint8_t itemCount{0};
  std::uint8_t couponIndex{0};
  std::uint8_t addressTier{0};
  std::uint8_t routeHints{0};
  std::uint16_t deadlineMinutes{0};
  std::uint32_t customerHash{0};
  std::uint8_t loyaltyPoints{0};
  std::uint8_t creditScore{0};
  std::uint8_t priorReturns{0};
  std::uint8_t promoFlags{0};

  // 扩展字段（原保留字节，供新增模块使用）。
  std::uint8_t courierPrefs{0};   // 骑手偏好位
  std::uint8_t vehicleType{0};    // 车型（0-255，部分路径未掩码，埋点见 courier.cpp）
  std::uint8_t installments{0};   // 分期数（0-15，0 触发除零埋点）
  std::uint8_t hazardClass{0};    // 危化等级
  std::uint8_t customsRegion{0};  // 关区
  std::uint8_t insuranceLevel{0}; // 保价等级
  std::uint8_t deliveryWindow{0}; // 配送窗口
  std::uint8_t routeMode{0};      // 路由模式
};

struct Order {
  OrderHeader header;
  std::uint8_t itemBytes[kMaxItems * kItemSize]; // 每个条目 kItemSize 字节，扁平存储
  std::size_t numItems{0};
  std::size_t itemCount() const { return numItems; }
};

// 从缓冲区解析订单；返回是否格式有效（头 + 声明的条目数完整）。
bool parseOrder(const std::uint8_t *data, std::size_t size, Order &out);

// 打印头部的可读描述（用于测试/调试）。
const char *serviceName(Service s);

} // namespace od

#endif // ORDER_DISPATCH_ORDER_HPP
