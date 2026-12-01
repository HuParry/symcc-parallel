// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_WAREHOUSE_HPP
#define ORDER_DISPATCH_WAREHOUSE_HPP

#include "item.hpp"
#include "order.hpp"

#include <cstdint>

namespace od {

// 汇总全单的商品统计。
struct Totals {
  std::uint32_t subtotal{0};
  std::uint32_t weight{0};
  std::uint32_t volume{0};
  unsigned coldUnits{0};
  unsigned fragileUnits{0};
  unsigned hazardousUnits{0};
  unsigned restrictedUnits{0};
  unsigned oversizedUnits{0};
  unsigned remoteUnits{0};   // 来自非本仓区的条目数
  unsigned serializedUnits{0};
  unsigned dangerousUnits{0};
  unsigned ageRestrictedUnits{0};
  unsigned prescriptionUnits{0};
};

struct WarehousePlan {
  Totals totals;
  bool singleWarehouse{true};
  bool crossDock{false};
  bool anyColdWarehouse{false};
  bool anyHazmatWarehouse{false};
  unsigned distinctWarehouses{0};
  bool overflow{false}; // 单品数量/体积超过单个仓的容量上限
  std::uint32_t capacityPenalty{0};
};

// 汇总并做仓库分配与容量/分区判定。
WarehousePlan planWarehouses(const Order &order, const ItemClassification *items);

} // namespace od

#endif // ORDER_DISPATCH_WAREHOUSE_HPP
