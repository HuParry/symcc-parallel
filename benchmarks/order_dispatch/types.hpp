// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef ORDER_DISPATCH_TYPES_HPP
#define ORDER_DISPATCH_TYPES_HPP

#include <cstddef>
#include <cstdint>
#include <cstring>

// 订单调度系统的公共类型与小端序字节读取工具。
// 所有读取都做边界检查：越界时返回 0，保证程序对任意长度输入都可重复、无未定义行为。

namespace od {

constexpr std::size_t kHeaderSize = 48;
constexpr std::size_t kItemSize = 12;
constexpr std::size_t kMaxItems = 24;
constexpr std::size_t kMaxInputSize = kHeaderSize + kMaxItems * kItemSize; // 336

// 从缓冲区读一个字节，越界返回 0。
inline std::uint8_t readU8(const std::uint8_t *data, std::size_t size,
                           std::size_t off) {
  return off < size ? data[off] : 0;
}

// 小端序 16 位。
inline std::uint16_t readU16(const std::uint8_t *data, std::size_t size,
                             std::size_t off) {
  return std::uint16_t(readU8(data, size, off)) |
         (std::uint16_t(readU8(data, size, off + 1)) << 8);
}

// 小端序 32 位。
inline std::uint32_t readU32(const std::uint8_t *data, std::size_t size,
                             std::size_t off) {
  return std::uint32_t(readU16(data, size, off)) |
         (std::uint32_t(readU16(data, size, off + 2)) << 16);
}

// 埋点：故意触发空指针写崩溃（SIGSEGV），供 fuzzer/符号执行发现。
// 每个埋点用不同的 id（映射到不同偏移地址），便于事后区分是哪个 bug。
inline void crashNullWrite(unsigned id) {
  volatile int *p = nullptr;
  *reinterpret_cast<volatile int *>(reinterpret_cast<std::uintptr_t>(p) +
                                    id * 16) = 0;
}

enum class Service : std::uint8_t {
  Standard = 0,
  Express = 1,
  SameDay = 2,
  Scheduled = 3,
  Pickup = 4,
  Freight = 5,
  Bulk = 6,
  Subscription = 7,
};

enum class Category : std::uint8_t {
  Food = 0,
  Electronics = 1,
  Furniture = 2,
  Apparel = 3,
  Cosmetics = 4,
  Medicine = 5,
  Alcohol = 6,
  Tobacco = 7,
  Chemicals = 8,
  Batteries = 9,
  Liquid = 10,
  Frozen = 11,
  Fresh = 12,
  Bulky = 13,
  Fragile = 14,
  Documents = 15,
};

enum class Payment : std::uint8_t {
  Card = 0,
  Wallet = 1,
  Cod = 2,
  Invoice = 3,
  Points = 4,
  GiftCard = 5,
  Split = 6,
  Escrow = 7,
};

enum class AddressTier : std::uint8_t {
  Metro = 0,
  Urban = 1,
  Suburban = 2,
  Rural = 3,
  Remote = 4,
  Island = 5,
  Mountain = 6,
  PoBox = 7,
};

} // namespace od

#endif // ORDER_DISPATCH_TYPES_HPP
