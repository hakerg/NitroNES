#pragma once
#include <cstdint>
#include <type_traits>

template <typename T>
class DelayedPin {
public:
    DelayedPin(T initial = T{}) : current(initial), target(initial), countdown(-1) {}

    // Planuje zmianę stanu na wartość `new_target` za `delay` cykli/taktów
    void set(T new_target, int delay) {
        target = new_target;
        countdown = delay;
        if (countdown <= 0) {
            current = target;
            countdown = -1;
        }
    }

    // Posuwa czas (timer) do przodu. Zwraca `true` DOKŁADNIE w momencie, gdy licznik
    // osiągnie 0 i nowa wartość zastąpi starą.
    bool tick() {
        if (countdown <= 0 || --countdown > 0) return false;
        current = target;
        countdown = -1;
        return true;
    }

    // Natychmiastowo nadpisuje stan, resetując jakiekolwiek opóźnienia
    void force(T val) {
        current = val;
        target = val;
        countdown = -1;
    }

    T get() const { return current; }
    T getTarget() const { return target; }
    bool isPending() const { return countdown >= 0; }
    int getDelay() const { return countdown; }

    // Zwraca stan, w jakim pin znajdował się określoną liczbę cykli w tył względem tarczy docelowej
    // (symuluje rejestr przesuwny i sprawdzenie wczesnego odczepu potoku).
    T getTap(int cycles_ago) const {
        if (countdown < 0) return current;
        if (countdown <= cycles_ago) return target;
        return current;
    }

    operator T() const { return current; }
    DelayedPin& operator=(T val) { force(val); return *this; }

private:
    T current;
    T target;
    int countdown;
};

// Rejestr przesuwny o stałej głębokości N: w odróżnieniu od DelayedPin (który
// modeluje POJEDYNCZE zaplanowane przejście), opóźnia CIĄGŁY sygnał o dokładnie
// N taktów, poprawnie nawet gdy wartość zmienia się co takt (np. impuls trwający
// wiele kolejnych taktów). N jest parametrem szablonu, bo to stała sprzętowa
// znana w czasie kompilacji — brak alokacji, brak osobnego licznika do pomylenia.
template <typename T, int N>
class ShiftDelay {
    static constexpr int W = std::is_same_v<T, bool> ? 1 : int(sizeof(T) * 8);
    static_assert(N * W <= 64);
    static constexpr uint64_t VALUE_MASK = (uint64_t(1) << W) - 1;
    static constexpr uint64_t MASK = N * W == 64 ? ~uint64_t(0) : (uint64_t(1) << (N * W)) - 1;

public:
    explicit ShiftDelay(T initial = T{}) { force(initial); }

    // Wsuwa `value` na bieżący takt, zwraca wartość sprzed dokładnie N taktów.
    T tick(T value) {
        const T out = T((bits >> ((N - 1) * W)) & VALUE_MASK);
        bits = ((bits << W) | (uint64_t(value) & VALUE_MASK)) & MASK;
        return out;
    }

    void force(T val) {
        bits = 0;
        for (int i = 0; i < N; ++i) bits = (bits << W) | (uint64_t(val) & VALUE_MASK);
    }

private:
    uint64_t bits = 0;
};
