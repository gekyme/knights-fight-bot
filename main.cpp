#include "strategy.hpp"

#include <kf/sdk/Client.hpp>
#include <Security/Security.h>
#include <cpr/cpr.h>
#include <kf/sdk/http/SseFrameParser.hpp>
#include <exception>
#include <iostream>
#include <stdexcept>

namespace {
constexpr char api[] = "https://knights-fight.ru/api";
constexpr char name[] = "shaman228";

template<class T>
T checked(kf::Result<T> result) {
    if (!result) throw std::runtime_error(result.error().message);
    return std::move(*result);
}

std::string password() {
    const void* keys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData};
    const void* values[] = {kSecClassGenericPassword, CFSTR("knights-fight.ru"),
                            CFSTR("shaman228"), kCFBooleanTrue};
    auto query = CFDictionaryCreate(nullptr, keys, values, 4, nullptr, nullptr);
    CFTypeRef found = nullptr;
    auto status = SecItemCopyMatching(query, &found);
    CFRelease(query);
    if (status != errSecSuccess)
        throw std::runtime_error("Пароль недоступен в Связке ключей. Код " + std::to_string(status));

    auto data = static_cast<CFDataRef>(found);
    auto bytes = reinterpret_cast<const char*>(CFDataGetBytePtr(data));
    std::string secret(bytes, CFDataGetLength(data));
    CFRelease(data);
    return secret;
}

std::string joinMatch(kf::Client& client, const std::string& mode) {
    if (mode == "ranked") return checked(client.joinLobby()).matchId;

    for (const auto& duel : checked(client.listDuels())) {
        if (duel.challenger == "Dragon")
            return checked(client.joinDuel(duel.id)).matchId;
    }
    throw std::runtime_error("У Dragon сейчас нет открытой дуэли");
}

bool ready(const kf::MatchState& state, bool first, int lastTurn) {
    if (state.status == "Finished" || state.turnNumber <= lastTurn) return false;
    const auto& player = first ? state.fighter1 : state.fighter2;
    return player.isAlive && player.bufferedMovesCount == 0;
}

void fight(kf::Client& client, const std::string& id) {
    std::cout << "https://knights-fight.ru/match/" << id << std::endl;
    auto state = checked(client.matchState(id));
    bool first = state.fighter1.name == name;
    if (!first && state.fighter2.name != name) throw std::runtime_error("Участник не найден");

    int lastTurn = -1;
    auto sendMove = [&] {
        if (!ready(state, first, lastTurn)) return;
        auto action = chooseMove(state, first);
        int turn = state.turnNumber + 1;
        checked(client.sendCommand(action, turn));
        lastTurn = state.turnNumber;
        std::cout << turn << " " << kf::toString(action) << std::endl;
    };

    auto url = kf::Config{api}.matchStreamUrlFor(id);
    while (state.status != "Finished") {
        sendMove();
        kf::http::SseFrameParser parser;
        std::exception_ptr error;
        auto onData = [&](std::string chunk, intptr_t) {
            try {
                for (const auto& data : parser.feed(chunk)) {
                    auto frame = kf::parseMatchEventFrameText(data);
                    if (!frame || frame->state.turnNumber < state.turnNumber) continue;
                    state = std::move(frame->state);
                }
                sendMove();
                return state.status != "Finished";
            } catch (...) {
                error = std::current_exception();
                return false;
            }
        };

        cpr::Get(cpr::Url{url}, cpr::Header{{"Accept", "text/event-stream"}},
                 cpr::LowSpeed{1, 3}, cpr::Timeout{65000}, cpr::WriteCallback{onData});
        if (error) std::rethrow_exception(error);
        if (state.status != "Finished") state = checked(client.matchState(id));
    }

    auto winner = state.winner;
    if (state.winner == "Fighter1") winner = state.fighter1.name;
    if (state.winner == "Fighter2") winner = state.fighter2.name;
    std::cout << "Победитель " << winner << std::endl;
}
}

int main(int argc, char** argv) try {
    std::string mode = argc == 2 ? argv[1] : "";
    if (mode != "duel" && mode != "ranked") {
        std::cerr << "Запуск: knight duel | ranked\n";
        return 2;
    }
    kf::Client client{kf::Config{api}};
    checked(client.login(name, password()));
    auto id = joinMatch(client, mode);
    if (!id.empty()) fight(client, id);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
