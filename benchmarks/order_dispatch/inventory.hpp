// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_INVENTORY_HPP
#define ORDER_DISPATCH_INVENTORY_HPP

#include "item.hpp"
#include "order.hpp"

#include <cstdint>

namespace od {

struct InventoryPlan {
  bool allInStock{true};
  unsigned backorderUnits{0};
  unsigned lowStockUnits{0};
  unsigned reservedUnits{0};
  bool stockAlert{false};   // 缺货告警
  bool crossDockNeeded{false};
};

// 库存检查 / 备货 / 预留。内含一个中深埋点（见 inventory.cpp）。
InventoryPlan planInventory(const Order &order,
                            const ItemClassification *items);

} // namespace od

#endif // ORDER_DISPATCH_INVENTORY_HPP
