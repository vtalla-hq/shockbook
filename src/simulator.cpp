#include "simulator.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <queue>
#include <stdexcept>
#include <tuple>
#include <vector>

#include "auction.hpp"
#include "order_book.hpp"
#include "rng.hpp"

namespace {

enum class Who { Maker, Sniper, Noise };
enum class Kind { News, Quote, Take, Auction };

struct Event {
    Time time;
    std::uint64_t tie;  // order within one nanosecond: news first, messages at random, auctions last
    std::uint64_t seq;  // order in which events were scheduled
    Kind kind;
    Who who = Who::Maker;
    Side side = Side::Buy;
    Price price = 0;  // Take: limit. Quote: the V the market maker quoted around.
    Qty qty = 0;
    Time arrived = 0;  // Take: when the order reached the exchange, before any speed bump

    bool operator>(const Event& o) const {
        return std::tie(time, tie, seq) > std::tie(o.time, o.tie, o.seq);
    }
};

constexpr std::uint64_t kNewsTie = 0;
constexpr std::uint64_t kAuctionTie = std::numeric_limits<std::uint64_t>::max();

struct Account {
    std::int64_t cash = 0;
    Qty position = 0;
};

class Simulation {
public:
    explicit Simulation(const Config& c)
        : c_(c), news_rng_(c.seed * 4 + 0), noise_rng_(c.seed * 4 + 1), tie_rng_(c.seed * 4 + 2),
          auction_rng_(c.seed * 4 + 3), v_(start_value(c)), auction_(v_, c.tie_break) {}

    Result run() {
        schedule_news();
        schedule_noise();
        send_quote(0, 0);
        while (!events_.empty()) {
            const Event e = events_.top();
            events_.pop();
            advance_clock(e.time);
            switch (e.kind) {
                case Kind::News: on_news(e); break;
                case Kind::Quote: on_quote(e); break;
                case Kind::Take: on_take(e); break;
                case Kind::Auction: on_auction(); break;
            }
        }
        r_.maker_pnl = value_of(Who::Maker);
        r_.sniper_pnl = value_of(Who::Sniper);
        r_.noise_pnl = value_of(Who::Noise);
        r_.elapsed = now_;
        return r_;
    }

private:
    // High enough that V - s stays positive however the jumps fall.
    static Price start_value(const Config& c) { return 1'000 + c.half_spread + c.jump * c.news_events; }

    // --- scheduling -------------------------------------------------------------------------------
    void push(Event e) {
        e.seq = next_seq_++;
        events_.push(e);
    }

    std::uint64_t random_tie() { return 1 + tie_rng_.bits() / 2; }

    void schedule_news() {
        for (std::int64_t i = 1; i <= c_.news_events; ++i)
            push({.time = i * c_.news_gap + news_rng_.below(c_.news_gap / 2), .tie = kNewsTie, .seq = 0,
                  .kind = Kind::News, .side = news_rng_.below(2) ? Side::Buy : Side::Sell});
    }

    void schedule_noise() {
        if (c_.noise_interval == 0) return;
        const Time end = (c_.news_events + 1) * c_.news_gap;
        for (Time t = noise_rng_.exponential(c_.noise_interval); t < end; t += noise_rng_.exponential(c_.noise_interval)) {
            const Side side = noise_rng_.below(2) ? Side::Buy : Side::Sell;
            send_take(Who::Noise, t, side, side == Side::Buy ? kMaxPrice : 1, 1 + noise_rng_.below(3));
        }
    }

    // A liquidity-taking order reaching the exchange at `arrival`. The speed bump holds these only.
    void send_take(Who who, Time arrival, Side side, Price limit, Qty qty) {
        const Time bump = c_.design == Design::SpeedBump ? c_.bump : 0;
        push({.time = arrival + bump, .tie = random_tie(), .seq = 0, .kind = Kind::Take, .who = who,
              .side = side, .price = limit, .qty = qty, .arrived = arrival});
    }

    void send_quote(Time sent, Time latency) {
        // Two quotes landing in the same nanosecond share a tie, so seq keeps them in sending order.
        if (sent + latency != last_quote_arrival_) last_quote_tie_ = random_tie();
        last_quote_arrival_ = sent + latency;
        push({.time = last_quote_arrival_, .tie = last_quote_tie_, .seq = 0, .kind = Kind::Quote, .price = v_});
    }

    // Auctions with no new messages cannot trade, so only schedule the ones that matter.
    void schedule_auction() {
        const Time at = (now_ + c_.batch - 1) / c_.batch * c_.batch;
        if (at == next_auction_) return;
        next_auction_ = at;
        push({.time = at, .tie = kAuctionTie, .seq = 0, .kind = Kind::Auction});
    }

    // --- traders ----------------------------------------------------------------------------------
    void on_news(const Event& e) {
        const Price move = e.side == Side::Buy ? c_.jump : -c_.jump;
        v_ += move;
        r_.maker_revaluation += account(Who::Maker).position * move;
        ++r_.news;
        news_time_ = now_;
        sniped_ = recovered_ = false;

        send_quote(now_, c_.maker_latency);
        if (c_.jump <= c_.half_spread) return;
        const Price limit = e.side == Side::Buy ? v_ - 1 : v_ + 1;  // at least one tick of profit
        for (std::int64_t i = 0; i < c_.snipers; ++i)
            send_take(Who::Sniper, now_ + c_.sniper_latency, e.side, limit, c_.quote_size);
    }

    // --- exchange ---------------------------------------------------------------------------------
    bool batching() const { return c_.design == Design::Batch; }

    OrderId new_id(Who who) {
        owner_.push_back(who);
        return owner_.size() - 1;
    }

    void on_quote(const Event& e) {
        const std::array old_ids = quote_ids_;
        quote_ids_ = {new_id(Who::Maker), new_id(Who::Maker)};
        const std::array fresh{NewOrder{quote_ids_[0], Side::Buy, e.price - c_.half_spread, c_.quote_size},
                               NewOrder{quote_ids_[1], Side::Sell, e.price + c_.half_spread, c_.quote_size}};
        quote_is_fresh_ = e.price == v_;
        if (batching()) {
            auction_.replace(old_ids, fresh);
            schedule_auction();
        } else {
            book_.replace(old_ids, fresh, trades_);
            settle();
            note_recovery();
        }
    }

    void on_take(const Event& e) {
        const OrderId id = new_id(e.who);
        if (e.who == Who::Noise) {
            ++r_.noise_orders;
            r_.noise_qty_sent += e.qty;
            r_.noise_wait += now_ - e.arrived;
        }
        if (batching()) {
            auction_.ioc(id, e.side, e.price, e.qty);
            schedule_auction();
            if (e.who == Who::Noise) r_.noise_wait += next_auction_ - now_;
        } else {
            book_.ioc(id, e.side, e.price, e.qty, trades_);
            settle();
        }
    }

    void on_auction() {
        auction_.clear(auction_rng_, trades_);
        settle();
        note_recovery();
    }

    void note_recovery() {
        if (r_.news == 0 || recovered_ || !quote_is_fresh_) return;
        recovered_ = true;
        r_.recovery += now_ - news_time_;
    }

    // --- accounting -------------------------------------------------------------------------------
    Account& account(Who who) { return accounts_[static_cast<std::size_t>(who)]; }
    std::int64_t value_of(Who who) { return account(who).cash + account(who).position * v_; }

    void settle() {
        bool maker_filled = false;
        for (const Trade& t : trades_) {
            const Who buyer = owner_[t.buy], seller = owner_[t.sell];
            account(buyer).cash -= t.price * t.qty;
            account(buyer).position += t.qty;
            account(seller).cash += t.price * t.qty;
            account(seller).position -= t.qty;

            const std::int64_t seller_edge = (t.price - v_) * t.qty;
            for (const auto& [me, other, edge] : {std::tuple{buyer, seller, -seller_edge}, {seller, buyer, seller_edge}}) {
                if (me == Who::Noise) {
                    r_.noise_qty_filled += t.qty;
                    r_.noise_cost -= edge;
                }
                if (me != Who::Maker) continue;
                maker_filled = true;
                if (other == Who::Noise) r_.maker_from_noise += edge;
                if (other == Who::Sniper) {
                    r_.maker_from_snipers += edge;
                    if (!sniped_) ++r_.sniped;
                    sniped_ = true;
                }
            }
        }
        trades_.clear();
        if (maker_filled) send_quote(now_, c_.maker_latency);  // replenish
    }

    void advance_clock(Time t) {
        const auto bid = batching() ? auction_.best_bid() : book_.best_bid();
        const auto ask = batching() ? auction_.best_ask() : book_.best_ask();
        if (bid && ask) {
            r_.two_sided += t - now_;
            r_.spread_time += (*ask - *bid) * (t - now_);
        }
        now_ = t;
    }

    const Config c_;
    Rng news_rng_, noise_rng_, tie_rng_, auction_rng_;  // separate, so designs share news and noise
    Price v_;
    OrderBook book_;
    Auction auction_;
    Result r_;

    std::priority_queue<Event, std::vector<Event>, std::greater<>> events_;
    std::uint64_t next_seq_ = 0;
    Time now_ = 0;
    Time next_auction_ = -1;

    std::vector<Who> owner_{Who::Maker, Who::Maker};    // indexed by order ID; 0 and 1 are never sent
    std::array<OrderId, 2> quote_ids_{0, 1};
    Time last_quote_arrival_ = -1;
    std::uint64_t last_quote_tie_ = 0;
    bool quote_is_fresh_ = false;

    Time news_time_ = 0;
    bool sniped_ = false;
    bool recovered_ = false;

    std::vector<Trade> trades_;
    std::array<Account, 3> accounts_;
};

void validate(const Config& c) {
    const auto require = [](bool ok, const char* message) {
        if (!ok) throw std::invalid_argument(message);
    };
    require(c.news_events >= 0 && c.snipers >= 0 && c.noise_interval >= 0, "counts and intervals cannot be negative");
    require(c.jump >= 0 && c.half_spread > 0, "jump must be at least 0 and half spread at least 1");
    require(c.quote_size > 0 && c.quote_size <= kMaxQty, "quote size out of range");
    require(c.sniper_latency >= 0 && c.maker_latency >= 0 && c.bump >= 0, "latencies cannot be negative");
    require(c.news_gap > 1, "news gap must be at least 2 ns");
    require(c.design != Design::Batch || c.batch > 0, "batch auctions need a positive interval");
    require(2 * (1'000 + c.half_spread + c.jump * (c.news_events + 1)) < kMaxPrice, "prices could leave the valid range");
    // A sniped quote is restored one batch and one maker latency after the snipe. News must wait for that.
    const Time settled = std::max(c.sniper_latency + c.bump, c.maker_latency) + c.maker_latency + 2 * c.batch;
    require(settled < c.news_gap / 2, "news events could overlap");
}

}  // namespace

Result simulate(const Config& config) {
    validate(config);
    return Simulation(config).run();
}
