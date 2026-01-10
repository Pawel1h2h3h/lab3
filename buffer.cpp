#include "monitor.h"
#include <iostream>
#include <thread>
#include <unistd.h>
#include <atomic>
#include <vector>


struct Buffer {
    static const int SIZE = 50;
    int data[SIZE];
    unsigned int in, outEven, outOdd;
    unsigned int count, evenCount, oddCount;

    Buffer() : in(0), outEven(0), outOdd(0), count(0), evenCount(0), oddCount(0) {
        for (int i = 0; i < SIZE; ++i) {
            data[i] = -1; // -1 oznacza puste miejsce (liczby są z zakresu 0..49)
        }
    }

    void put(int num) {
        unsigned int pos = in;
        for (unsigned int i = 0; i < SIZE; ++i) {
            if (data[pos] == -1) {
                data[pos] = num;
                in = (pos + 1) % SIZE;
                ++count;
                if (num % 2 == 0) {
                    ++evenCount;
                } else {
                    ++oddCount;
                }
                return;
            }
            pos = (pos + 1) % SIZE;
        }
        // jeśli tu dojdziemy, to bufor był pełny wbrew założeniom
    }

    // pomocnicze zdejmowanie z pozycji outIdx
    int remAt(unsigned int &outIdx) {
        int num = data[outIdx];
        data[outIdx] = -1;
        --count;
        if (num % 2 == 0) {
            --evenCount;
        } else {
            --oddCount;
        }
        outIdx = (outIdx + 1) % SIZE;
        return num;
    }

    // zdejmij liczbę parzystą, zaczynając od outEven
    int remEven() {
        unsigned int pos = outEven;
        for (unsigned int i = 0; i < SIZE; ++i) {
            if (data[pos] != -1 && (data[pos] % 2 == 0)) {
                outEven = pos;
                return remAt(outEven);
            }
            pos = (pos + 1) % SIZE;
        }
        return -1; // nie powinno się zdarzyć przy canConsEven()==true
    }

    // zdejmij liczbę nieparzystą, zaczynając od outOdd
    int remOdd() {
        unsigned int pos = outOdd;
        for (unsigned int i = 0; i < SIZE; ++i) {
            if (data[pos] != -1 && (data[pos] % 2 != 0)) {
                outOdd = pos;
                return remAt(outOdd);
            }
            pos = (pos + 1) % SIZE;
        }
        return -1;
    }

    void print() {
        for (int i = 0; i < SIZE; ++i) {
            std::cout << data[i] << ",";
        }
        std::cout << std::endl;
    }

    void printState() {
        // podsumowanie stanu bufora
        std::cout << "[END] count=" << count
                << " even=" << evenCount
                << " odd="  << oddCount << "\n";
    }
};


// --- semafory globalne ---

Semaphore mutex(1);
Semaphore prodEvenSem(0);
Semaphore prodOddSem(0);
Semaphore consEvenSem(0);
Semaphore consOddSem(0);

// --- liczniki czekających wątków ---

unsigned int numOfProdEvenWaiting = 0U;
unsigned int numOfProdOddWaiting  = 0U;
unsigned int numOfConsEvenWaiting = 0U;
unsigned int numOfConsOddWaiting  = 0U;


class Benchmark {
    private:
        Buffer buffer;
        std::atomic<bool> running{true};
        int nextEven = 0;
        int nextOdd  = 1;
    public:

        Buffer& getBuff(){return buffer;}
        void fillBuff(){
            while (buffer.count < buffer.SIZE)
            {
                int num = buffer.count;
                buffer.put(num);
            }

        }


    // --- Producenci/Konsumenci ---

        void producerEven() {
            while (running) {
                mutex.p();

                // czekanie aż warunek produkcji będzie spełniony
                if (running && !canProdEven()) {
                    ++numOfProdEvenWaiting;
                    mutex.v();
                    prodEvenSem.p();
                    --numOfProdEvenWaiting;
                }

                if (!running) {
                    mutex.v();
                    break;
                }

                int num = generateNextEvenNumber();
                std::cout << "[Produced EVEN]: " << num << std::endl;
                buffer.put(num);

                // sygnalizuj jeden wątek, który potencjalnie może ruszyć
                if (numOfProdOddWaiting > 0U && canProdOdd()) {
                    prodOddSem.v();
                } else if (numOfConsEvenWaiting > 0U && canConsEven()) {
                    consEvenSem.v();
                } else if (numOfConsOddWaiting > 0U && canConsOdd()) {
                    consOddSem.v();
                }
                else {
                    mutex.v();
                }
                usleep(100000); // 100ms
            }
        }

        void producerOdd() {
            while (running) {
                mutex.p();

                if (running && !canProdOdd()) {
                    ++numOfProdOddWaiting;
                    mutex.v();
                    prodOddSem.p();
                    --numOfProdOddWaiting;
                }

                if (!running) {
                    mutex.v();
                    break;
                }

                int num = generateNextOddNumber();
                std::cout << "[Produced ODD]: " << num << std::endl;
                buffer.put(num);

                if (numOfProdEvenWaiting > 0U && canProdEven()) {
                    prodEvenSem.v();
                } else if (numOfConsEvenWaiting > 0U && canConsEven()) {
                    consEvenSem.v();
                } else if (numOfConsOddWaiting > 0U && canConsOdd()) {
                    consOddSem.v();
                }

                else {
                    mutex.v();
                }
                usleep(100000); // 100ms
            }
        }

        void consumerOdd() {
            while (running) {
                mutex.p();

                if (running && !canConsOdd()) {
                    ++numOfConsOddWaiting;
                    mutex.v();
                    consOddSem.p();
                    --numOfConsOddWaiting;
                }

                if (!running) {
                    mutex.v();
                    break;
                }

                int num = buffer.remOdd();
                std::cout << "[Consumed ODD]: " << num << std::endl;

                if (numOfConsEvenWaiting > 0U && canConsEven()) {
                    consEvenSem.v();
                } else if (numOfProdEvenWaiting > 0U && canProdEven()) {
                    prodEvenSem.v();
                } else if (numOfProdOddWaiting > 0U && canProdOdd()) {
                    prodOddSem.v();
                }

                else {
                    mutex.v();
                }
                usleep(100000); // 100ms
            }
        }

        void consumerEven() {
            while (running) {
                mutex.p();

                if (running && !canConsEven()) {
                    ++numOfConsEvenWaiting;
                    mutex.v();
                    consEvenSem.p();
                    --numOfConsEvenWaiting;
                }

                if (!running) {
                    mutex.v();
                    break;
                }

                int num = buffer.remEven();
                std::cout << "[Consumed EVEN]: " << num << std::endl;

                if (numOfConsOddWaiting > 0U && canConsOdd()) {
                    consOddSem.v();
                } else if (numOfProdEvenWaiting > 0U && canProdEven()) {
                    prodEvenSem.v();
                } else if (numOfProdOddWaiting > 0U && canProdOdd()) {
                    prodOddSem.v();
                }
                else {
                    mutex.v();
                }
                usleep(100000); // 100ms
            }
        }

        // --- prosty generator liczb parzystych modulo 50 ---

        int generateNextEvenNumber() {
            int result = nextEven;
            nextEven = (nextEven + 2) % 50;
            return result;
        }

        int generateNextOddNumber() {
            int result = nextOdd;
            nextOdd = (nextOdd + 2) % 50;
            // utrzymujemy nieparzystość w zakresie 1..49
            if (nextOdd >= 50) nextOdd = 1;
            return result;
        }

        // --- warunki dla konsument/producent ---

        bool canProdEven() {
            //  wolne miejsce i mniej niż 10 parzystych
            return buffer.count < Buffer::SIZE && buffer.evenCount < 10;
        }

        bool canProdOdd() {
            //  wolne miejsce i parzystych jest więcej niż nieparzystych
            return buffer.count < Buffer::SIZE && buffer.evenCount > buffer.oddCount;
        }

        bool canConsEven() {
            //  co najmniej 3 liczby w buforze i jest jakaś parzysta
            return buffer.count >= 3 && buffer.evenCount > 0;
        }

        bool canConsOdd() {
            // co najmniej 7 liczb w buforze i jest jakaś nieparzysta
            return buffer.count >= 7 && buffer.oddCount > 0;
        }

        void runScenario(int nProdEven, int nProdOdd,
                        int nConsEven, int nConsOdd,
                        bool startFull,
                        const std::string &name,
                        int durationMs = 1000)
        {
        // ustaw stan początkowy bufora
        buffer = Buffer();          // wyczyść
        if (startFull) {
            fillBuff();
        }
        nextEven = 0;
        nextOdd  = 1;

        std::cout << "\n=== SCENARIUSZ: " << name
                << " | startFull=" << (startFull ? "YES" : "NO") << " ===\n";

        running = true;
        std::vector<std::thread> threads;

        for (int i = 0; i < nProdEven; ++i)
            threads.emplace_back([this]{ producerEven(); });

        for (int i = 0; i < nProdOdd; ++i)
            threads.emplace_back([this]{ producerOdd(); });

        for (int i = 0; i < nConsEven; ++i)
            threads.emplace_back([this]{ consumerEven(); });

        for (int i = 0; i < nConsOdd; ++i)
            threads.emplace_back([this]{ consumerOdd(); });

        // trochę czasu
        std::this_thread::sleep_for(std::chrono::milliseconds(durationMs));

        // zatrzymujemy test
        running = false;

        // pobudź wszystkich, którzy śpią na semaforach (zeby nie zaciął się test)
        for (int i = 0; i < 10; ++i) {
            prodEvenSem.v();
            prodOddSem.v();
            consEvenSem.v();
            consOddSem.v();
        }

        for (auto &t : threads) t.join();


        buffer.print();
        buffer.printState();
    }


};


int main(int argc, char* argv[]) {
    Benchmark b;

    if (argc < 3) {
        std::cerr << "Usage: " << argv[0]
                  << " <testId> <isFull(0/1)> [durationMs]\n\n"
                  << "testId options:\n"
                  << "  1  - 1 prodEven\n"
                  << "  2  - 1 prodOdd\n"
                  << "  3  - 1 consEven\n"
                  << "  4  - 1 consOdd\n"
                  << "  5  - 1 prodEven, 1 prodOdd\n"
                  << "  6  - 1 consEven, 1 consOdd\n"
                  << "  7  - 1 prodEven, 1 consEven\n"
                  << "  8  - 1 prodOdd, 1 consOdd\n"
                  << "  9  - 1 of each\n"
                  << "  10 - 2 of each\n";
        return 1;
    }

    const int testId = std::atoi(argv[1]);
    const bool full = (std::atoi(argv[2]) != 0);
    const int durationMs = (argc >= 4) ? std::atoi(argv[3]) : 1000;

    switch (testId) {
        case 1:
            b.runScenario(1, 0, 0, 0, full, "1 prodEven", durationMs);
            break;
        case 2:
            b.runScenario(0, 1, 0, 0, full, "1 prodOdd", durationMs);
            break;
        case 3:
            b.runScenario(0, 0, 1, 0, full, "1 consEven", durationMs);
            break;
        case 4:
            b.runScenario(0, 0, 0, 1, full, "1 consOdd", durationMs);
            break;
        case 5:
            b.runScenario(1, 1, 0, 0, full, "1 prodEven, 1 prodOdd", durationMs);
            break;
        case 6:
            b.runScenario(0, 0, 1, 1, full, "1 consEven, 1 consOdd", durationMs);
            break;
        case 7:
            b.runScenario(1, 0, 1, 0, full, "1 prodEven, 1 consEven", durationMs);
            break;
        case 8:
            b.runScenario(0, 1, 0, 1, full, "1 prodOdd, 1 consOdd", durationMs);
            break;
        case 9:
            b.runScenario(1, 1, 1, 1, full, "1 of each", durationMs);
            break;
        case 10:
            b.runScenario(2, 2, 2, 2, full, "2 of each", durationMs);
            break;
        default:
            std::cerr << "Unknown testId=" << testId << ". Run without args to see options.\n";
            return 2;
    }

    return 0;
}

