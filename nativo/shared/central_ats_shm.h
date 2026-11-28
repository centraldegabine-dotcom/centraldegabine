// Central ATS - memória compartilhada entre o plugin do jogo (DLL) e o app (EXE).
// O plugin escreve uma vez por quadro; o app lê quando quiser.
// Protocolo "seqlock": o plugin deixa `seq` ímpar enquanto escreve e par quando termina.
#pragma once

#include <cstdint>

#define CENTRAL_ATS_SHM_NAME L"Local\\CentralATS_Telemetry_v3"
#define CENTRAL_ATS_SHM_VERSION 3u
#define CENTRAL_ATS_MAX_EVENTS 8u

enum CentralAtsGame : uint32_t {
  CENTRAL_GAME_UNKNOWN = 0,
  CENTRAL_GAME_ETS2 = 1,
  CENTRAL_GAME_ATS = 2,
};

#pragma pack(push, 4)
// Acontecimentos do jogo: multa, pedágio, entrega, balsa, trem...
struct CentralAtsEvent {
  uint32_t seq;           // número do evento (1, 2, 3...); 0 = vazio
  uint32_t reserved;
  char id[32];            // "player.fined", "job.delivered"...
  char text[96];          // infração, origem/destino da balsa...
  char text2[64];
  int64_t amount;         // valor em dinheiro (multa, pagamento, receita)
  float value;            // distância (km), dano da carga etc.
  int32_t xp;
};

struct CentralAtsTelemetry {
  uint32_t version;       // CENTRAL_ATS_SHM_VERSION
  volatile uint32_t seq;  // ímpar = escrevendo
  uint64_t updatedTick;   // GetTickCount64() do último quadro
  uint32_t game;          // CentralAtsGame
  uint32_t gameVersion;   // major << 16 | minor (versão da API de telemetria do jogo)

  uint8_t pluginLoaded;   // 1 enquanto o jogo está aberto com o plugin
  uint8_t paused;
  uint8_t engineOn;
  uint8_t parkingBrake;
  uint8_t fuelWarning;
  uint8_t lowBeam;
  uint8_t highBeam;
  uint8_t blinkerLeft;
  uint8_t blinkerRight;
  uint8_t hasJob;
  uint8_t trailerAttached;
  uint8_t electricOn;     // painel ligado (chave na primeira posição)

  uint32_t gameTimeMin;   // minutos desde o início do jogo (dia 1 = segunda)
  int32_t nextRestMin;    // minutos até precisar descansar

  float speed;            // m/s (negativo de ré)
  float rpm;
  float rpmMax;
  int32_t gear;           // marcha mostrada no painel (0 = N, negativo = ré)
  float cruiseSpeed;      // m/s (0 = desligado)
  float fuel;             // litros
  float fuelCapacity;     // litros
  float fuelAvg;          // litros/km
  float fuelRange;        // km
  float oilTemp;          // °C
  float waterTemp;        // °C
  float battery;          // V
  float airPressure;      // psi
  float odometer;         // km
  float wearEngine;
  float wearTransmission;
  float wearCabin;
  float wearChassis;
  float wearWheels;
  float navDistance;      // m
  float navTime;          // s
  float navSpeedLimit;    // m/s

  double posX;
  double posY;
  double posZ;
  float heading;          // 0..1, 0 = norte, anti-horário
  float pitch;
  float roll;

  uint64_t income;
  uint32_t deliveryTimeMin;
  uint32_t plannedKm;
  float cargoMass;        // kg

  // painel do motorista
  float throttle;         // 0..1 (pedal efetivo)
  float brake;            // 0..1
  float adblue;           // litros
  float adblueCapacity;   // litros
  float cargoDamage;      // 0..1
  float trailerBody;      // desgaste do reboque 0..1
  float trailerChassis;
  float trailerWheels;
  uint32_t retarder;      // degrau atual do retarder
  uint32_t retarderSteps; // quantos degraus o caminhão tem
  uint32_t forwardGears;
  uint8_t motorBrake;
  uint8_t hazard;
  uint8_t wipers;
  uint8_t diffLock;

  // Textos em UTF-8
  char truckBrand[64];
  char truckName[64];
  char cargo[96];
  char sourceCity[64];
  char sourceCompany[64];
  char destinationCity[64];
  char destinationCompany[64];

  uint32_t eventCount;    // total de eventos desde que o jogo abriu
  uint32_t reserved1;
  CentralAtsEvent events[CENTRAL_ATS_MAX_EVENTS];  // anel: events[(seq - 1) % MAX]
  char truckId[64];       // código do caminhão no jogo (ex.: "freightliner.cascadia2024")
};

// Cabeça do motorista (para a tela extra presa na cabine): memória separada, para não mudar o tamanho
// da telemetria (o app e a DLL da tela abrem com o tamanho que conhecem). Só o plugin escreve.
#define CENTRAL_ATS_HEAD_SHM_NAME L"Local\\CentralATS_Head_v1"
struct CentralAtsHead {
  volatile uint32_t seq;       // seqlock, como na telemetria
  uint32_t valid;              // 1 = o jogo está mandando
  float x, y, z;               // posição da cabeça em relação à padrão, no espaço da cabine (m; x direita, y cima, z trás)
  float heading, pitch, roll;  // direção da cabeça (voltas: 1 = 360°; heading positivo = para a esquerda)
  uint64_t updatedTick;        // GetTickCount64() da última atualização
};
#pragma pack(pop)
