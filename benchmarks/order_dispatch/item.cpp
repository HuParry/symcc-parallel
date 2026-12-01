// SPDX-License-Identifier: GPL-3.0-or-later
#include "item.hpp"

namespace od {

Item parseItem(const std::uint8_t *bytes, std::size_t idx) {
  Item it;
  const std::size_t base = idx * kItemSize;
  it.category = static_cast<Category>(bytes[base + 0] & 15u);
  it.quantity = (bytes[base + 1] & 63u) + 1u;
  it.unitPrice = std::uint16_t(bytes[base + 2]) | (std::uint16_t(bytes[base + 3]) << 8);
  it.unitWeight = bytes[base + 4];
  it.flags = bytes[base + 5];
  it.originWarehouse = bytes[base + 6] & 15u;
  it.shelfLife = bytes[base + 7];
  it.dimLength = bytes[base + 8];
  it.dimWidth = bytes[base + 9];
  it.dimHeight = bytes[base + 10];
  it.handlingCode = bytes[base + 11];
  return it;
}

ItemClassification classifyItem(const Item &it) {
  ItemClassification c;

  c.lineSubtotal = static_cast<std::uint32_t>(it.quantity) * it.unitPrice;

  // 单位重量等级映射：等级越高越重（非线性）。
  std::uint32_t uw;
  if (it.unitWeight < 16)
    uw = it.unitWeight + 1;
  else if (it.unitWeight < 48)
    uw = 16 + (it.unitWeight - 16) * 2;
  else if (it.unitWeight < 112)
    uw = 80 + (it.unitWeight - 48) * 4;
  else if (it.unitWeight < 192)
    uw = 336 + (it.unitWeight - 112) * 8;
  else
    uw = 976 + (it.unitWeight - 192) * 16;
  c.weight = static_cast<std::uint32_t>(it.quantity) * uw;

  // 体积代理 = 数量 * (长+宽+高+3)，量级控制在 16 位范围内，与体积限制匹配。
  const std::uint32_t linear =
      static_cast<std::uint32_t>(it.dimLength) +
      static_cast<std::uint32_t>(it.dimWidth) +
      static_cast<std::uint32_t>(it.dimHeight) + 3u;
  c.volume = static_cast<std::uint32_t>(it.quantity) * linear;

  c.fragile = (it.flags & 1u) != 0;
  c.coldChain = (it.flags & 2u) != 0;
  c.hazardous = (it.flags & 4u) != 0;
  c.oversized = (it.flags & 8u) != 0;
  c.restricted = (it.flags & 16u) != 0;
  c.returnable = (it.flags & 32u) != 0;
  c.serialized = (it.flags & 64u) != 0;
  c.tempSensitive = (it.flags & 128u) != 0;

  // 类别规则：不同类别会覆盖/叠加各种判定。
  switch (it.category) {
  case Category::Alcohol:
    c.ageRestricted = true;
    c.restricted = true;
    c.fragile = true;
    break;
  case Category::Tobacco:
    c.ageRestricted = true;
    c.restricted = true;
    break;
  case Category::Medicine:
    c.prescription = true;
    c.restricted = true;
    break;
  case Category::Chemicals:
    c.hazardous = true;
    c.dangerous = true;
    break;
  case Category::Batteries:
    c.hazardous = true;
    if (it.unitWeight >= 80)
      c.dangerous = true;
    break;
  case Category::Liquid:
    c.fragile = true;
    if (it.unitWeight >= 160)
      c.dangerous = true;
    break;
  case Category::Frozen:
  case Category::Fresh:
    c.coldChain = true;
    c.tempSensitive = true;
    break;
  case Category::Bulky:
    c.oversized = true;
    break;
  case Category::Fragile:
    c.fragile = true;
    break;
  case Category::Food:
    if (it.shelfLife < 3)
      c.coldChain = true;
    break;
  case Category::Electronics:
    c.serialized = true;
    if (it.unitPrice >= 500)
      c.fragile = true;
    break;
  case Category::Furniture:
    c.oversized = true;
    if (it.unitWeight >= 96)
      c.fragile = true;
    break;
  case Category::Cosmetics:
    if (it.shelfLife < 30)
      c.restricted = true;
    break;
  case Category::Apparel:
    c.returnable = true;
    break;
  case Category::Documents:
    c.restricted = true;
    break;
  default:
    break;
  }

  // 尺寸本身也可能触发超规判定。
  if (!c.oversized &&
      (it.dimLength > 120 || it.dimWidth > 80 || it.dimHeight > 80))
    c.oversized = true;

  // 危化与超规组合升级为需要专门危险品处理。
  if (c.hazardous && c.oversized)
    c.dangerous = true;

  return c;
}

} // namespace od
