// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_COURIER_HPP
#define ORDER_DISPATCH_COURIER_HPP

#include "order.hpp"
#include "routing.hpp"
#include "warehouse.hpp"

#include <cstdint>

namespace od {

struct CourierPlan {
  const char *courierName{nullptr};
  unsigned vehicleClass{0};
  bool feasible{true};
  const char *infeasibleReason{nullptr};
  bool coldCapable{false};
  bool hazmatCapable{false};
  bool liftGateCapable{false};
};

// 骑手/车辆分派。内含一个浅层埋点（见 courier.cpp）。
CourierPlan planCourier(const Order &order, const RoutePlan &route,
                        const WarehousePlan &warehouse);

} // namespace od

#endif // ORDER_DISPATCH_COURIER_HPP
