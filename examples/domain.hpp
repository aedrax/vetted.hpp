// The validated types for this example, one line each.
//
// The example is a small online shop: orders, uploads, users, and server
// settings. List rules directly (they run in order and stop at the first
// failure), or bundle them with AllOf and Between.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <vetted.hpp>

// Fine for an example. A real project should qualify names (vetted::Validated)
// or pull in only the names it uses.
using namespace vetted;

constexpr int32_t kMaxChunkSize = 65536;

// FileOffset is bounded so that `offset + length` can never overflow int64_t.
// A rule promises exactly what it says. AtLeast<0> alone lets INT64_MAX
// through, and the addition in read_slice is then undefined behavior.
constexpr int64_t kMaxFileOffset = std::numeric_limits<int64_t>::max() - kMaxChunkSize;

using Quantity     = Validated<int16_t, Positive, AtMost<1000>>;   // items in one order line

// Gift wrap is offered for at most 5 items. A GiftQuantity is a Quantity with
// one more rule, so it is accepted wherever a Quantity is, with no re-check.
// The other direction is explicit: GiftQuantity::try_from(quantity).
using GiftQuantity = Quantity::With<AtMost<5>>;

// Shoes and socks are sold in pairs.
using PairQuantity = Quantity::With<Even>;

// Combining types. Both: a gift-wrapped pair, so 2 or 4. Common: what the two
// share, which is Quantity itself. Either: the promotion applies to small
// orders or to full pairs. A GiftPair is accepted wherever a GiftQuantity, a
// PairQuantity or a Quantity is, with no re-check.
using GiftPair      = Both<GiftQuantity, PairQuantity>;
using AnyQuantity   = Common<GiftQuantity, PairQuantity>;
using PromoQuantity = Either<GiftQuantity, PairQuantity>;
static_assert(std::is_same_v<AnyQuantity, Quantity>);
static_assert(std::is_same_v<GiftPair, Validated<int16_t, Positive, AtMost<1000>, AtMost<5>, Even>>);
using FileOffset   = Validated<int64_t, AtLeast<0>, AtMost<kMaxFileOffset>>;
using ChunkSize    = Validated<int32_t, PowerOfTwo, AtMost<kMaxChunkSize>>;  // read buffers
using ShippingDays = Validated<int32_t, In<1, 2, 5>>;                       // overnight, two-day, standard
using Percent      = Validated<int, Between<0, 100>>;

// A floor in the building. There is no floor 0 and no floor 13.
using Floor        = Validated<int, Between<-2, 50>, NotIn<0, 13>>;

// A coupon: a multiple of 5 percent up to 50, or exactly 100 (free).
// Named replaces the message the combinators would build ("a multiple of 5
// and <= 50, or one of {100}") with what it means.
using Coupon       = Validated<int, Named<AnyOf<AllOf<MultipleOf<5>, AtMost<50>>, In<100>>,
                                          "a multiple of 5 up to 50, or exactly 100">>;

// One type per rule in the toolbox, so each one shows up in the demo.
using SlotMinutes  = Validated<int32_t, Positive, MultipleOf<15>, AtMost<480>>;  // meeting length
using DiskOffset   = Validated<int64_t, NonNegative, Aligned<512>>;              // on a block boundary
using Step         = Validated<int32_t, NonZero>;                                // for a countdown, may be negative
using ColorChannel = Validated<int32_t, FitsInBits<8>>;                          // 0..255
using Permissions  = Validated<uint16_t, OnlyBits<0x7>>;                         // read, write, execute
using RowIndex     = Validated<int, AtLeast<0>, LessThan<256>>;                  // half-open [0, 256)
using Price        = Validated<double, Finite, GreaterThan<0.0>, AtMost<1000000.0>>;
constexpr bool solo_or_pairs(int players) { return players == 1 || players % 2 == 0; }
using PlayerCount  = Validated<int, Satisfies<solo_or_pairs, "1 or an even number">>;  // see "One-off rules" in vetted.hpp
using RetryDelay   = Validated<int32_t, NonNegative>;                            // milliseconds
using ImageWidth   = Validated<int32_t, Positive, Even>;                         // video encoders need even sizes
using PanelSize    = Validated<int32_t, Positive, Odd>;                          // odd, so a vote cannot tie
using Temperature  = Validated<int32_t, FitsIn<int8_t>>;                         // parsed as int, stored in one byte
using SharePerms   = Validated<uint16_t, HasBits<0x1>, OnlyBits<0x7>>;           // bit 0 (read) must be set
using Locale       = Validated<const char*, NotNull>;

// Containers: any T with a size() that you can iterate. Text: any T that converts to string_view.
using Attachment   = Validated<std::vector<uint8_t>, NonEmpty, SizeAtMost<1024>>;
using Scores       = Validated<std::vector<int16_t>, NonEmpty, Each<Between<0, 100>>>;
using Milestones   = Validated<std::vector<Percent>, NonEmpty, Sorted, Unique>;  // elements already validated
using ListenPort   = Validated<uint16_t, PortNumber>;
using DisplayName  = Validated<std::string_view, NonEmpty, SizeAtMost<32>, Printable>;
using DeviceMac    = Validated<std::string_view, MacAddress>;
using SessionId    = Validated<std::string_view, Uuid>;
using Comment      = Validated<std::string, Utf8, CharactersAtMost<140>>;      // 140 characters, not bytes
using CountryCode  = Validated<std::string_view, SizeIs<2>, OnlyChars<"ABCDEFGHIJKLMNOPQRSTUVWXYZ">>;
using Username     = Validated<std::string_view, SizeBetween<3, 16>,
                                                 OnlyChars<"abcdefghijklmnopqrstuvwxyz0123456789_">>;
using ReportName   = Validated<std::string_view, StartsWith<"report-">, Contains<"-q">, EndsWith<".pdf">>;
using ApiHost      = Validated<std::string_view, Hostname>;
using ServerAddress= Validated<std::string_view, IpAddress>;                     // IPv4 or IPv6
using ContactEmail = Validated<std::string_view, EmailAddress>;
using WebhookUrl   = Validated<std::string_view, Url, StartsWith<"https://">>;
using SearchTerm   = Validated<std::string_view, NotBlank>;                      // "   " finds nothing
using LogLevel     = Validated<std::string_view, InText<"debug", "info", "error">>;
using WorkerCount  = Validated<std::string_view, AnyOf<InText<"auto">, ReadsAs<uint16_t>>>;  // stays text

// The same rules, and two types that do not mix.
using CustomerId   = Validated<int64_t, Positive, Tag<"customer">>;
using InvoiceId    = Validated<int64_t, Positive, Tag<"invoice">>;
static_assert(!std::is_convertible_v<CustomerId, InvoiceId>);

// Settings that an operator changes while the shop runs. A Var rule takes a
// reference to a variable and reads it when a value is built. The variable
// must have static storage duration. Make it a std::atomic if another thread
// writes it. See "Rules against a variable" in vetted.hpp.
inline std::atomic<int16_t> stock_on_hand{250};                 // written by the warehouse thread
inline int32_t     min_order_cents     = 500;
inline int32_t     shelf_count         = 12;
inline double      free_shipping_over  = 50.0;
inline int32_t     pack_size           = 6;
inline int64_t     sector_size         = 4096;
inline int32_t     open_hour           = 9;
inline int32_t     close_hour          = 17;
inline std::size_t id_bits             = 12;
inline uint16_t    allowed_perms       = 0x7;
inline uint16_t    required_perms      = 0x1;
inline std::vector<int32_t> shipping_options{1, 2, 5};
inline std::vector<int>     closed_floors{0, 13};
inline std::size_t sku_length          = 8;
inline std::size_t min_password_length = 8;
inline std::size_t max_review_length   = 140;
inline std::size_t max_city_length     = 20;
inline std::size_t min_tags            = 1;
inline std::size_t max_tags            = 5;
inline std::string sku_prefix          = "SKU-";
inline std::string report_suffix       = ".pdf";
inline std::string promo_tag           = "-promo";
inline std::string coupon_alphabet     = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

// One type per Var rule in the toolbox.
using InStockQuantity = Quantity::With<AtMostVar<stock_on_hand>>;          // a Quantity, with no re-check
using OrderCents      = Validated<int32_t, AtLeastVar<min_order_cents>>;
using ShelfIndex      = Validated<int32_t, NonNegative, LessThanVar<shelf_count>>;
using FreeShipTotal   = Validated<double, Finite, GreaterThanVar<free_shipping_over>>;
using PackQuantity    = Validated<int32_t, Positive, MultipleOfVar<pack_size>>;
using SectorOffset    = Validated<int64_t, NonNegative, AlignedVar<sector_size>>;
using DeliveryHour    = Validated<int32_t, BetweenVar<open_hour, close_hour>>;
using TenantId        = Validated<int32_t, FitsInBitsVar<id_bits>>;
using UserPerms       = Validated<uint16_t, OnlyBitsVar<allowed_perms>>;
using SharedPerms     = Validated<uint16_t, HasBitsVar<required_perms>, OnlyBitsVar<allowed_perms>>;
using CustomShipping  = Validated<int32_t, InVar<shipping_options>>;
using OpenFloor       = Validated<int, Between<-2, 50>, NotInVar<closed_floors>>;
using Sku             = Validated<std::string_view, SizeIsVar<sku_length>, StartsWithVar<sku_prefix>>;
using Password        = Validated<std::string_view, Secret, SizeAtLeastVar<min_password_length>>;  // not in messages
using ReviewText      = Validated<std::string, Utf8, SizeAtMostVar<max_review_length>>;
using CityName        = Validated<std::string, Utf8, CharactersAtMostVar<max_city_length>>;
using TagList         = Validated<std::vector<std::string>, SizeBetweenVar<min_tags, max_tags>>;
using ReportFile      = Validated<std::string_view, EndsWithVar<report_suffix>>;
using PromoCode       = Validated<std::string_view, ContainsVar<promo_tag>>;
using CouponCode      = Validated<std::string_view, SizeIs<8>, OnlyCharsVar<coupon_alphabet>>;

// A Var rule bound to a constexpr variable still runs at compile time.
inline constexpr int32_t kMaxRetries = 5;
using RetryCount      = Validated<int32_t, NonNegative, AtMostVar<kMaxRetries>>;

// Validated types compose into structs like any other member. An Order can
// only be built from a valid Quantity, ShippingDays and Percent, so the whole
// struct carries the same guarantee. If you have one, every field passed.
struct Order {
    Quantity     quantity;
    ShippingDays shipping;
    Percent      discount;
};

// No hidden cost. The struct has the same layout as one with raw int fields.
struct OrderRaw { int16_t quantity; int32_t shipping; int discount; };
static_assert(sizeof(Order) == sizeof(OrderRaw));
static_assert(alignof(Order) == alignof(OrderRaw));
static_assert(std::is_trivially_copyable_v<Order>);

// A rule can span several fields. Validated<T> works for any T, so wrap a
// struct and write a rule that reads the whole thing. Here, each field is
// valid on its own, but the pair must also fit inside the largest file the
// service stores. Neither FileOffset nor ChunkSize can promise that alone.
constexpr int64_t kMaxFileBytes = int64_t{1} << 20;

struct FileRange {
    FileOffset offset;
    ChunkSize  length;
};

struct WithinFile {
    static constexpr bool passes(const FileRange& r) {
        return r.offset + r.length <= kMaxFileBytes;  // cannot overflow: see kMaxFileOffset
    }
    static std::string requirement() {
        return "offset + length <= " + std::to_string(kMaxFileBytes);
    }
};

using Slice = Validated<FileRange, WithinFile>;
