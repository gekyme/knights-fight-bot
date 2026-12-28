#include "strategy.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using namespace kf;
using enum Command;

struct Point {
    int x, y;
    bool operator==(const Point&) const = default;
    Point operator+(Point b) const { return {x + b.x, y + b.y}; }
    Point operator-(Point b) const { return {x - b.x, y - b.y}; }
    Point operator*(int n) const { return {x * n, y * n}; }
    int edgeDistance() const { return std::min({x, y, 19 - x, 19 - y}); }
    int length() const { return std::abs(x) + std::abs(y); }
};

constexpr Point steps[] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};

struct Knight {
    Point pos;
    int facing, hp;
    MainWeapon weapon;
    OffhandItem item;
    bool horse, reverse, ring;
    int pushes = 0;

    Point front() const { return steps[facing]; }

    int ahead(Point target) const {
        auto d = target - pos;
        return d.x * front().x + d.y * front().y;
    }

    bool hits(Point target) const {
        auto d = target - pos;
        int range = d.length();
        if (weapon == MainWeapon::Bow)
            return (d.x == 0 || d.y == 0) && (range == 3 || range == 4);
        if (weapon == MainWeapon::Sword)
            return ahead(target) == 1 && range <= 2;
        return range > 0 && range <= 2 && ahead(target) == range;
    }

    bool blocks(Command action, Point attacker) const {
        return action == HitOff && item == OffhandItem::Shield && ahead(attacker) > 0;
    }

    Point destination(Command action, Point enemy) {
        if (action == TurnLeft) facing = (facing + 3) % 4;
        if (action == TurnRight) facing = (facing + 1) % 4;
        if (action != Move) return pos;
        auto step = front() * (reverse ? -1 : 1);
        auto next = pos + step * (horse ? 2 : 1);
        if (next == enemy) return horse ? next + step : pos;
        return next;
    }
};

Knight readKnight(const FighterState& f) {
    Knight knight{};
    knight.pos = {f.position.x, f.position.y};
    knight.facing = static_cast<int>(parseDirection(f.direction).value());
    knight.hp = f.hitPoints;
    knight.weapon = parseMainWeapon(f.mainWeapon).value();
    knight.item = parseOffhandItem(f.offhandItem).value();

    for (const auto& name : f.activeBonuses) {
        auto bonus = parseBonusType(name);
        if (bonus == BonusType::Horse) knight.horse = true;
        if (bonus == BonusType::Reverse) knight.reverse = true;
        if (bonus == BonusType::Ring) knight.ring = true;
    }
    return knight;
}

struct Bonus {
    Point pos;
    BonusType type;
    bool active;

    double value(Point player, int turn) const {
        if (!active) return 0;
        int distance = (pos - player).length();
        int lastTurn = 5 * (pos.edgeDistance() + 1);
        if (turn + distance > lastTurn) return 0;

        double weight = 1.0 - distance / 19.0;
        if (type == BonusType::Ring) return 50 * weight;
        if (type == BonusType::Heart || type == BonusType::Bolt) return 70 * weight;
        return 0;
    }
};

struct Board {
    Knight us, them;
    int turn, edge;
    bool first;
    std::array<Bonus, 2> bonuses{};

    void collect(Knight& player, Knight& enemy) {
        for (auto& bonus : bonuses) {
            if (!bonus.active || bonus.pos != player.pos) continue;
            bonus.active = false;
            switch (bonus.type) {
                case BonusType::Heart: ++player.hp; break;
                case BonusType::Bolt: --enemy.hp; break;
                case BonusType::Ring: player.ring = true; break;
                case BonusType::Horse: player.horse = true; break;
                case BonusType::Reverse: player.reverse = true; break;
                case BonusType::Tp: std::swap(player.pos, enemy.pos); break;
                case BonusType::Storm: --player.hp; --enemy.hp; break;
            }
        }
    }

    void displace(const Knight& player, Knight& enemy) {
        if (player.item == OffhandItem::Shield) return;
        bool hook = player.item == OffhandItem::GrapplingHook;
        for (int i = 1; i <= (hook ? 5 : 1); ++i) {
            Point cell = player.pos + player.front() * i;
            Point landing = cell + player.front() * (hook ? -2 : 2);
            if (landing == player.pos) landing = player.pos - player.front();
            if (cell == enemy.pos) {
                enemy.pos = landing;
                return;
            }
            for (auto& bonus : bonuses) {
                if (bonus.active && bonus.pos == cell) {
                    bonus.pos = landing;
                    return;
                }
            }
        }
    }

    void applyRings() {
        if (!us.ring && !them.ring) return;
        Point delta = them.pos - us.pos;
        Point step{std::clamp(delta.x, -1, 1), std::clamp(delta.y, -1, 1)};
        if (us.pushes) {
            us.pos = us.pos - step;
            --us.pushes;
        }
        if (them.pushes) {
            them.pos = them.pos + step;
            --them.pushes;
        }
        if (delta == step) {
            if (us.ring) them.pushes = 2;
            if (them.ring) us.pushes = 2;
        }
    }

    void play(Command mine, Command reply) {
        Point ourMove = us.destination(mine, them.pos);
        Point theirMove = them.destination(reply, us.pos);
        if (ourMove != theirMove) {
            us.pos = ourMove;
            them.pos = theirMove;
        }

        collect(us, them);
        collect(them, us);
        if (first && mine == HitOff) displace(us, them);
        if (reply == HitOff) displace(them, us);
        if (!first && mine == HitOff) displace(us, them);

        bool weHit = mine == HitMain && us.hp > 0 && us.hits(them.pos);
        bool theyHit = reply == HitMain && them.hp > 0 && them.hits(us.pos);
        if (weHit && !them.blocks(reply, us.pos)) --them.hp;
        if (theyHit && !us.blocks(mine, them.pos)) --us.hp;
        applyRings();

        ++turn;
        if (turn % 5 == 0) ++edge;
        if (us.pos.edgeDistance() < edge) --us.hp;
        if (them.pos.edgeDistance() < edge) --them.hp;

        for (auto& bonus : bonuses) {
            if (!bonus.active) continue;
            if (bonus.pos.edgeDistance() < edge) bonus.active = false;
            if (mine == HitMain && us.hits(bonus.pos)) bonus.active = false;
            if (reply == HitMain && them.hits(bonus.pos)) bonus.active = false;
        }
    }

    double value(const Knight& player, const Knight& enemy) const {
        int center = std::abs(2 * player.pos.x - 19) + std::abs(2 * player.pos.y - 19);
        double score = 100 * player.hp;
        score -= (turn < 20 ? 0.65 : 2.0) * center;
        if (player.ring) score += 55;
        score -= 12 * player.pushes;
        if (player.hits(enemy.pos)) score += 32;
        if (player.weapon == MainWeapon::Bow) {
            Point d = enemy.pos - player.pos;
            score -= 4 * std::min({std::abs(d.x), std::abs(d.y), 2});
            score -= 3 * std::min(std::abs(d.length() - 3), 3);
        }
        if (player.ahead(enemy.pos) > 0) score += 3;
        double bestBonus = 0;
        for (const auto& bonus : bonuses)
            bestBonus = std::max(bestBonus, bonus.value(player.pos, turn));
        return score + bestBonus;
    }
};

struct Choice {
    Command action;
    double score;
};

Choice search(const Board& board, int depth) {
    if (board.us.hp <= 0 && board.them.hp <= 0) return {HitMain, 0};
    if (board.us.hp <= 0) return {HitMain, -1000};
    if (board.them.hp <= 0) return {HitMain, 1000};
    if (depth == 0)
        return {HitMain, board.value(board.us, board.them) - board.value(board.them, board.us)};

    constexpr Command actions[] = {HitMain, Move, TurnLeft, TurnRight, HitOff};
    bool farApart = (board.us.pos - board.them.pos).length() > 8;
    Choice best{Move, -1e9};
    for (auto action : actions) {
        bool attack = action == HitMain || action == HitOff;
        if (board.turn < 10 && farApart && attack) continue;

        double worst = 1e9;
        double total = 0;
        for (auto reply : actions) {
            Board next = board;
            next.play(action, reply);
            double result = search(next, depth - 1).score;
            worst = std::min(worst, result);
            total += result;
        }
        double score = 0.72 * worst + 0.28 * total / std::size(actions);
        if (action == Move) score += 0.1;
        if (score > best.score) best = {action, score};
    }
    return best;
}
}

kf::Command chooseMove(const kf::MatchState& state, bool first) {
    Board board{readKnight(state.fighter1), readKnight(state.fighter2),
                state.turnNumber, state.boundsMin.x, first};
    if (!first) std::swap(board.us, board.them);
    size_t count = std::min(board.bonuses.size(), state.bonuses.size());
    for (size_t i = 0; i < count; ++i) {
        const auto& b = state.bonuses[i];
        board.bonuses[i] = {{b.position.x, b.position.y}, kf::parseBonusType(b.type).value(),
                            !b.isCollected && !b.isDestroyed && b.hitPoints > 0};
    }
    return search(board, 3).action;
}
