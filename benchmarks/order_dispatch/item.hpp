// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_ITEM_HPP
#define ORDER_DISPATCH_ITEM_HPP

#include "types.hpp"

#include <cstdint>

namespace od {

// 单个商品条目，从 kItemSize 字节解析。
struct Item {
  Category category{Category::Food};
  std::uint8_t quantity{0};       // 低 6 位 + 1
  std::uint16_t unitPrice{0};
  std::uint8_t unitWeight{0};     // 单位重量等级
  std::uint8_t flags{0};          // bit0 易碎 bit1 冷链 bit2 危化 bit3 超规 bit4 受限 bit5 可退 bit6 序列化 bit7 温敏
  std::uint8_t originWarehouse{0};
  std::uint8_t shelfLife{0};      // 保质期(天)
  std::uint8_t dimLength{0};
  std::uint8_t dimWidth{0};
  std::uint8_t dimHeight{0};
  std::uint8_t handlingCode{0};
};

struct ItemClassification {
  std::uint32_t lineSubtotal{0}; // 数量 * 单价
  std::uint32_t weight{0};       // 数量 * 单位重量(按等级放大)
  std::uint32_t volume{0};       // 数量 * 长宽高
  bool fragile{false};
  bool coldChain{false};
  bool hazardous{false};
  bool oversized{false};
  bool restricted{false};
  bool returnable{false};
  bool serialized{false};
  bool tempSensitive{false};
  bool ageRestricted{false};
  bool prescription{false};
  bool dangerous{false}; // 需要特殊危化处理的综合判定
};

// 从扁平字节数组的第 idx 个条目解析出 Item。
Item parseItem(const std::uint8_t *bytes, std::size_t idx);

// 对条目做分类与基础量计算（含大量类别分支）。
ItemClassification classifyItem(const Item &it);

} // namespace od

#endif // ORDER_DISPATCH_ITEM_HPP
