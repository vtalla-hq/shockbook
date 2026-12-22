# Shockbook spec

**Question.** When surprise news hits, which exchange rules best protect liquidity providers:
continuous matching, an asymmetric speed bump, or frequent batch auctions?

## Types
Integers everywhere in the engine: `Price` (ticks, 1 to 1e9), `Qty` (1 to 1e6), `Time` (ns), `OrderId`.
A `Trade` is `{buy id, sell id, price, qty}`. The caps make every product fit in 64 bits.

## Matching rules (continuous)
- Price-time priority. Trades execute at the resting order's price. Partial fills keep queue position.
- **Limit:** match, then rest the remainder. **Market / IOC:** match, then discard the remainder.
- **Cancel:** by ID, via an index. An unknown ID returns `UnknownId` and changes nothing.
- **Replace** (atomic): check every new order; if any is bad, change nothing. Otherwise cancel all the old
  IDs, then add all the new orders. Old IDs that already filled are skipped. The new order loses time priority.
- **Rejects:** `BadQty`, `BadPrice`, `DuplicateId` (the ID is currently resting). Quantity is checked first,
  then price, then ID.

## Matching rules (batch)
- Orders collect; auctions run at multiples of `tau`. A message arriving exactly at a boundary is included.
  Cancels and replaces act on the collected orders before clearing. Market and IOC orders last one auction.
- Clearing price: most volume, then least |demand - supply|, then closest to the previous clearing price, then lower.
  (The last rule never binds: demand - supply only falls as price rises, so the tied prices form one
  unbroken range, and that has a single tick closest to any integer price.)
- **Surplus variant.** The rule above lets a lone market order trade at an old price far outside the quote. The
  alternative, reported beside it, inserts one step before "closest to the previous price": if buyers are left
  over take the highest tied price, if sellers are left over the lowest, never past the outermost real limit.
- Fill by price priority. At the marginal price, ration pro rata (rounded down), with leftover units
  given one each by seeded random draw. Unfilled limits carry over.

## Event order
Events sort by `(time, tie, sequence number)`. `tie` puts news first and auctions last; messages get a seeded
random `tie`, so same-nanosecond arrivals are processed in random order. Messages from the market maker to
itself in the same nanosecond keep their sending order. Same seed, same output. News, noise and ties use
separate random streams, so every design sees the same news and the same noise orders.

## Traders
`V` is public. News `i` arrives at `i*gap + uniform[0, gap/2)` and moves `V` by +J or -J. All learn it at once.
- **Market maker:** quotes `V-s` / `V+s`, size `q`. On news, or after a fill, sends one replace, arriving `Lm` later.
- **Snipers (N):** if `J > s`, each sends an IOC for `q`, limit one tick better than `V`, arriving `Ls` later.
- **Noise:** Poisson arrivals at the exchange, random side, size 1 to 3, market orders.
- **Speed bump:** market and IOC orders (snipers and noise) wait a further `D`. Quote updates do not.

## Metrics
- Snipe rate: share of news events after which a sniper traded with the market maker.
- Market maker P&L = edge against noise + edge against snipers + inventory revaluation. Edge is price versus `V`
  at the trade. Total is cash + position * final `V`. In an auction, buyers and sellers have no natural
  pairing, so they are paired in a seeded random order.
- **Trading P&L** (the two edge terms) drives the experiments. Revaluation averages zero because jump
  directions are symmetric and independent of position; leaving it out only removes variance.
- Quoted spread and share of time quoted two-sided; time from news until the new quote is live;
  noise cost per unit versus `V`; noise waiting time and fill rate.
- P&L over all traders sums to exactly zero.

## Assumptions
One market maker, one asset, public news, constant latencies, fixed jump size, no fees, no inventory limit or
aversion, noise demand that does not react to the spread, and news far enough apart not to overlap.

## Checks
Rule tests; 100k+ random operations against a slow reference book; hand-worked auctions and a brute-force
price search; the known-answer table within 99% confidence; ASan and UBSan.
