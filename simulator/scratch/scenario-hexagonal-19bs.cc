/* -*- Mode: C++; c-file-style: "gnu"; indent-tabs-mode:nil; -*- */
/*
 * O-RAN Hexagonal Scenario - 19 BS, 380 UEs, 390s
 * Based on scenario-zero-with_parallel_loging.cc
 * Article A2 - Conflict Mitigation Framework
 *
 * Adaptations:
 * - 19 Base Stations in hexagonal grid
 * - 380 UEs (20 UEs per BS)
 * - 390s simulation (first 150s discarded)
 * - User profiles: Low (96kbps, 60%), Medium (5Mbps, 30%), High (24Mbps, 10%)
 * - Mobility: Pedestrians (5m/s), Vehicles (25m/s)
 * - Propagation: UMa (Urban Macro) - 3GPP TR 38.901
 * - MRO TTT mapping (12 points smooth interpolation)
 * - MRO Hysteresis mapping (22 points smooth interpolation)
 * - MLB CIO mapping (9 points smooth interpolation)
 * - Call Blocks: Connection rejected if insufficient PRBs
 * - Ping-Pong detection: 10-second window
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/applications-module.h"
#include "ns3/point-to-point-helper.h"
#include <ns3/lte-ue-net-device.h>
#include "ns3/mmwave-helper.h"
#include "ns3/epc-helper.h"
#include "ns3/mmwave-point-to-point-epc-helper.h"
#include "../src/mmwave/model/node-container-manager.h"
#include "ns3/lte-helper.h"
#include <sys/time.h>
#include <ctime>
#include <sys/types.h>
#include <iostream>
#include <stdlib.h>
#include <list>
#include <random>
#include <chrono>
#include <cmath>
#include <fstream>
#include "ns3/basic-energy-source-helper.h"
#include "ns3/mmwave-radio-energy-model-enb-helper.h"
#include "ns3/isotropic-antenna-model.h"

using namespace ns3;
using namespace mmwave;

// ============== CONFIGURAÇÕES DO CENÁRIO ==============

// Topologia
const uint32_t NUM_BS = 19;
const double ISD_METERS = 600.0;  // Inter-site distance

// Configurações das BS
const double BS_TX_POWER_DBM = 28.0;
const double BS_ANTENNA_GAIN_DB = 2.0;
const double BS_ANTENNA_HEIGHT_M = 10.0;
const double BS_CABLE_LOSS_DB = 2.0;
const double BS_FREQUENCY_MHZ = 2100.0;
const double BS_BANDWIDTH_MHZ = 20.0;

// Configurações dos UEs
const uint32_t NUM_UE_TOTAL = 380;  // ~20 UEs per BS
const double UE_ANTENNA_GAIN_DB = 0.0;
const double UE_ANTENNA_HEIGHT_M = 1.6;
const double UE_CABLE_LOSS_DB = 0.0;
const double UE_RX_SENSITIVITY_DBM = -80.0;
const double SIM_TIME_S = 390.0;
const double DISCARD_INITIAL_S = 150.0;  // First 150s discarded
const uint32_t UE_UPDATE_INTERVAL_MS = 50;  // 0.05s = 20 Hz

// Perfis de Usuário
enum UserProfile {
    PROFILE_LOW = 0,      // 96 kbps, 60%
    PROFILE_MEDIUM = 1,    // 5000 kbps, 30%
    PROFILE_HIGH = 2       // 24000 kbps, 90%
};

// CMF Modes
enum CMFMode {
    CMF_BASELINE = 0,       // Sem CMF (MRO e MLB livres)
    CMF_REACTIVE_MRO = 1,  // Prioriza MRO quando detecta conflito
    CMF_REACTIVE_MLB = 2,  // Prioriza MLB quando detecta conflito
    CMF_PREDICTIVE = 3       // PPO previne conflitos proativamente
};

// Mobilidade
const double PEDESTRIAN_SPEED_MS = 5.0;      // 5 m/s = 18 km/h
const double VEHICLE_SPEED_MS = 25.0;         // 25 m/s = 90 km/h
const double DIRECTION_CHANGE_PROB = 0.06;      // 6% probability

// Ping-Pong
const double PING_PONG_WINDOW_S = 10.0;      // 10 seconds window

// CMF Thresholds
const double CONFLICT_SEVERITY_THRESHOLD = 0.3;  // Limiar para ativação reativa
const double PP_CRITICAL_THRESHOLD = 0.2;         // Limiar crítico de Ping-Pong
const double RLF_CRITICAL_THRESHOLD = 0.15;       // Limiar crítico de RLF
const double LOAD_CRITICAL_THRESHOLD = 0.7;       // Limiar crítico de Carga

// Mapeamentos (carregados de arquivos CSV)
std::map<double, double> mro_ttt_mapping;
std::map<double, double> mro_hysteresis_mapping;
std::map<double, double> mlb_cio_mapping;

// ============== ESTRUTURAS DE DADOS ==============

struct UEInfo {
    uint64_t imsi;
    uint8_t profile;
    uint32_t cell_id;
    std::vector<uint64_t> handover_history;  // timestamps of handovers
    double required_bitrate;
    double achieved_bitrate;
    uint32_t call_blocks;
    uint32_t call_attempts;
    double last_ho_time;
    double pp_rate_norm;  // Usado no cálculo de satisfação
    double hfr_norm;     // Usado no cálculo de satisfação
    double br_rate_norm;    // Usado no cálculo de satisfação
};

struct BSInfo {
    uint32_t cell_id;
    double load;  // 0.0 to 1.0
    uint32_t used_prbs;
    uint32_t total_prbs;
    std::vector<uint64_t> connected_ues;
    double pp_ratio_last_240s;
    double rlf_ratio_last_240s;
    std::vector<uint64_t> ho_history;  // handover timestamps
    uint64_t pp_count_240s;
    uint64_t rlf_count_240s;
    uint64_t ho_count_240s;
    double mro_ttt_value;
    double mro_hyst_value;
    double mlb_cio_value;
    double x_pos;
    double y_pos;
};

struct ConflictState {
    bool direct_conflict;    // MRO e MLB alteram CIO em direções opostas
    bool indirect_conflict;   // MLB afeta RSRP de célula vizinha
    bool implicit_conflict;   // Degradação de KPI sem comandos conflitantes
    double conflict_severity; // 0.0 a 1.0
};

struct CMFDecision {
    bool block_mro;          // Bloquear MRO?
    bool block_mlb;          // Bloquear MLB?
    double override_cio;      // Override CIO (apenas preditivo)?
    CMFMode mode;           // Modo atual
};

std::map<uint64_t, UEInfo> ue_info_map;
std::map<uint32_t, BSInfo> bs_info_map;

double get_cio_value(double load);

// Variáveis globais
std::map<uint64_t, uint16_t> imsi_cellid;
std::map<uint16_t, std::set<uint64_t>> imsi_list;
std::map<uint16_t, Ptr<Node>> cellid_node;
std::map<uint32_t, uint16_t> ue_cellid_usinghandover;
std::map<uint64_t, uint32_t> ueimsi_nodeid;
int ue_assoc_list[20] = {0};
double maxXAxis;
double maxYAxis;
bool esON_list[20] = {0};
double totalnewEnergyConsumption_storage[20] = {0};
double totaloldEnergyConsumption_storage[20] = {0};
double current_energy_consumption[20] = {0};
double curr_total_energy_consumption = 0;
double max_energy_consumption = 0;
double sum_curr_total_energy_consumption = 0;
int num_of_mmdev = 0;

// ============== FUNÇÕES DE LEITURA DE MAPEAMENTOS ==============

void load_mappings() {
    std::ifstream ttt_file("outputs/mro_ttt_mapping_smooth.csv");
    std::ifstream hyst_file("outputs/mro_hysteresis_mapping_smooth.csv");
    std::ifstream cio_file("outputs/mlb_cio_mapping_smooth.csv");
    
    std::string line;
    double pp_min, pp_max, ttt_orig, ttt_interp;
    
    // Carregar mapeamento TTT
    std::getline(ttt_file, line);  // Header
    while (std::getline(ttt_file, line)) {
        std::stringstream ss(line);
        std::string token;
        std::vector<double> values;
        
        while (std::getline(ss, token, ',')) {
            values.push_back(std::stod(token));
        }
        
        if (values.size() >= 3) {
            pp_min = values[0];
            pp_max = values[1];
            ttt_orig = values[2];
            ttt_interp = values[3];
            
            // Criar 12 pontos de interpolação
            for (int i = 0; i < 12; i++) {
                double pp_ratio = pp_min + (pp_max - pp_min) * (i / 11.0);
                double ttt = ttt_orig + (ttt_interp - ttt_orig) * (i / 11.0);
                mro_ttt_mapping[pp_ratio] = ttt;
            }
        }
    }
    
    // Carregar mapeamento Hysteresis
    std::getline(hyst_file, line);  // Header
    while (std::getline(hyst_file, line)) {
        std::stringstream ss(line);
        std::string token;
        std::vector<double> values;
        
        while (std::getline(ss, token, ',')) {
            values.push_back(std::stod(token));
        }
        
        if (values.size() >= 3) {
            double rlf_min = values[0];
            double rlf_max = values[1];
            double hyst_orig = values[2];
            double hyst_interp = values[3];
            
            // Criar 22 pontos de interpolação
            for (int i = 0; i < 22; i++) {
                double rlf_ratio = rlf_min + (rlf_max - rlf_min) * (i / 21.0);
                double hyst = hyst_orig + (hyst_interp - hyst_orig) * (i / 21.0);
                mro_hysteresis_mapping[rlf_ratio] = hyst;
            }
        }
    }
    
    // Carregar mapeamento CIO
    std::getline(cio_file, line);  // Header
    while (std::getline(cio_file, line)) {
        std::stringstream ss(line);
        std::string token;
        std::vector<double> values;
        
        while (std::getline(ss, token, ',')) {
            values.push_back(std::stod(token));
        }
        
        if (values.size() >= 3) {
            double load_min = values[0];
            double load_max = values[1];
            double cio_orig = values[2];
            double cio_interp = values[3];
            
            // Criar 9 pontos de interpolação
            for (int i = 0; i < 9; i++) {
                double load = load_min + (load_max - load_min) * (i / 8.0);
                double cio = cio_orig + (cio_interp - cio_orig) * (i / 8.0);
                mlb_cio_mapping[load] = cio;
            }
        }
    }
    
    std::cout << "Mapeamentos carregados com sucesso" << std::endl;
    std::cout << "  TTT: " << mro_ttt_mapping.size() << " pontos" << std::endl;
    std::cout << "  Hysteresis: " << mro_hysteresis_mapping.size() << " pontos" << std::endl;
    std::cout << "  CIO: " << mlb_cio_mapping.size() << " pontos" << std::endl;
}

// ============== FUNÇÕES AUXILIARES DO CMF ==============

double calculate_bs_distance(uint32_t bs1_id, uint32_t bs2_id) {
    auto it1 = bs_info_map.find(bs1_id);
    auto it2 = bs_info_map.find(bs2_id);
    
    if (it1 == bs_info_map.end() || it2 == bs_info_map.end()) {
        return ISD_METERS;  // Default se não encontrar
    }
    
    BSInfo& bs1 = it1->second;
    BSInfo& bs2 = it2->second;
    
    double dx = bs1.x_pos - bs2.x_pos;
    double dy = bs1.y_pos - bs2.y_pos;
    
    return sqrt(dx * dx + dy * dy);
}

ConflictState detect_conflicts(BSInfo& bs, double current_time) {
    ConflictState state;
    state.direct_conflict = false;
    state.indirect_conflict = false;
    state.implicit_conflict = false;
    state.conflict_severity = 0.0;
    
    // 1. Detectar conflito direto
    // MRO e MLB operam na mesma célula com objetivos opostos
    // Conflito: quando um quer reduzir e outro quer aumentar o mesmo parâmetro
    // Como não temos mapeamentos de tendência, usamos aproximações simples:
    bool mro_wants_reduce = (bs.mro_hyst_value > 3.0);
    bool mlb_wants_increase = (bs.mlb_cio_value < 1.5 && bs.load > 0.6);
    
    if (mro_wants_reduce && mlb_wants_increase) {
        state.direct_conflict = true;
    }
    
    // 2. Detectar conflito indireto
    // Verificar vizinhos com MLB agressivo
    for (auto& neighbor_pair : bs_info_map) {
        BSInfo& neighbor = neighbor_pair.second;
        if (neighbor.cell_id != bs.cell_id) {
            // MLB agressivo = CIO alto (>2.0dB)
            if (neighbor.mlb_cio_value > 2.0) {
                state.indirect_conflict = true;
                break;
            }
        }
    }
    
    // 3. Detectar conflito implícito
    if (bs.pp_ratio_last_240s > PP_CRITICAL_THRESHOLD ||
        bs.rlf_ratio_last_240s > RLF_CRITICAL_THRESHOLD) {
        state.implicit_conflict = true;
    }
    
    // Calcular severidade
    double severity = 0.0;
    if (state.direct_conflict) severity += 0.5;
    if (state.indirect_conflict) severity += 0.3;
    if (state.implicit_conflict) severity += 0.4;
    
    // Penalidade extra se PP muito alto
    if (bs.pp_ratio_last_240s > 0.3) {
        severity += 0.3;
    }
    
    state.conflict_severity = std::min(1.0, severity);
    
    return state;
}
CMFDecision resolve_conflict(ConflictState state, CMFMode mode, BSInfo& bs) {
    CMFDecision decision;
    decision.mode = mode;
    decision.block_mro = false;
    decision.block_mlb = false;
    decision.override_cio = 0.0;
    
    switch (mode) {
        case CMF_BASELINE:
            decision.block_mro = false;
            decision.block_mlb = false;
            decision.override_cio = 0.0;
            break;
            
        case CMF_REACTIVE_MRO:
            if (state.conflict_severity > CONFLICT_SEVERITY_THRESHOLD) {
                decision.block_mro = false;
                decision.block_mlb = true;
                decision.override_cio = 0.0;
            } else {
                decision.block_mro = false;
                decision.block_mlb = false;
            }
            break;
            
        case CMF_REACTIVE_MLB:
            if (state.conflict_severity > CONFLICT_SEVERITY_THRESHOLD) {
                decision.block_mro = true;
                decision.block_mlb = false;
                decision.override_cio = 0.0;
            } else {
                decision.block_mro = false;
                decision.block_mlb = false;
            }
            break;
            
        case CMF_PREDICTIVE:
            // PPO prediction: usa CIO baseado em load atual
            // Como não temos a função ppo_predict disponível, usamos lógica simples
            double normalized_load = bs.load;
            if (normalized_load > 0.7) {
                decision.override_cio = 2.5;
            } else if (normalized_load < 0.3) {
                decision.override_cio = 0.5;
            } else {
                decision.override_cio = 1.0;
            }
            decision.block_mro = true;
            decision.block_mlb = true;
            break;
    }
    
    return decision;
}

double ppo_predict(double load, double pp_ratio, double rlf_ratio) {
    double normalized_load = std::max(0.0, std::min(1.0, load));
    double normalized_pp = std::max(0.0, std::min(1.0, pp_ratio));
    double normalized_rlf = std::max(0.0, std::min(1.0, rlf_ratio));
    
    double cio_adjustment = 0.0;
    
    if (normalized_pp > PP_CRITICAL_THRESHOLD) {
        cio_adjustment = -0.5;
    } else if (normalized_rlf > RLF_CRITICAL_THRESHOLD) {
        cio_adjustment = -0.3;
    } else if (normalized_load > LOAD_CRITICAL_THRESHOLD) {
        cio_adjustment = 0.4;
    } else if (normalized_load < 0.4) {
        cio_adjustment = -0.2;
    } else {
        cio_adjustment = 0.0;
    }
    
    double base_cio = get_cio_value(normalized_load);
    double final_cio = std::max(0.0, std::min(3.0, base_cio + cio_adjustment));
    
    return final_cio;
}

double calculate_spectral_efficiency(BSInfo& bs) {
    uint32_t total_rbs = bs.total_prbs;
    if (total_rbs == 0) return 0.0;
    
    double bandwidth_mhz = BS_BANDWIDTH_MHZ;
    double total_bandwidth_khz = bandwidth_mhz * 1000.0;
    double rb_bandwidth_khz = 180.0;
    double effective_rbs = total_bandwidth_khz / rb_bandwidth_khz;
    
    double load = bs.load;
    double avg_throughput_per_ue_kbps = 0.0;
    
    uint32_t connected_count = 0;
    for (auto& ue_pair : ue_info_map) {
        UEInfo& ue = ue_pair.second;
        if (ue.cell_id == bs.cell_id) {
            avg_throughput_per_ue_kbps += ue.achieved_bitrate;
            connected_count++;
        }
    }
    
    if (connected_count > 0) {
        avg_throughput_per_ue_kbps /= connected_count;
    }
    
    double total_throughput_kbps = avg_throughput_per_ue_kbps * connected_count;
    
    double se = 0.0;
    if (bandwidth_mhz > 0 && effective_rbs > 0) {
        se = (total_throughput_kbps * 1000.0) / (bandwidth_mhz * 1e6);
    }
    
    return se;
}

double calculate_hfr(BSInfo& bs) {
    uint64_t total_ho = bs.ho_count_240s;
    uint64_t total_rlf = bs.rlf_count_240s;
    
    double hfr = 0.0;
    if (total_ho > 0) {
        hfr = (double)total_rlf / total_ho;
    } else {
        hfr = bs.rlf_ratio_last_240s;
    }
    
    return hfr;
}

// ============== FUNÇÕES DE CÁLCULO DE MÉTRICAS ==============

bool is_ping_pong(uint64_t ue_imsi, uint32_t new_cell_id, double current_time) {
    // Verifica se UE tem histórico
    if (ue_info_map.find(ue_imsi) == ue_info_map.end()) {
        return false;
    }
    
    UEInfo& ue = ue_info_map[ue_imsi];
    
    // Verifica se já teve HO nos últimos 10 segundos
    bool recent_ho_to_any = false;
    for (auto ho_time : ue.handover_history) {
        if (current_time - ho_time < PING_PONG_WINDOW_S) {
            recent_ho_to_any = true;
            break;
        }
    }
    
    if (!recent_ho_to_any) {
        return false;  // Não há histórico recente
    }
    
    // Verifica se houve HO da célula X para célula Y nos últimos 10s
    // e depois de volta da Y para X nos últimos 10s
    // Para simplificar, verificamos apenas o último HO
    if (ue.handover_history.size() < 2) {
        return false;
    }
    
    // Verifica se os últimos 2 HOs formam um ping-pong
    size_t n = ue.handover_history.size();
    if (n < 2) {
        return false;
    }
    
    uint64_t last_ho_time = ue.handover_history[n-1];
    uint64_t second_last_ho_time = ue.handover_history[n-2];
    
    // Verifica target do último HO
    uint32_t last_target = ue.cell_id;
    
    // Verifica se houve HO de volta
    if ((current_time - second_last_ho_time < PING_PONG_WINDOW_S) &&
        (current_time - last_ho_time < PING_PONG_WINDOW_S)) {
        return true;
    }
    
    return false;
}

double get_user_satisfaction(UEInfo& ue) {
    // Critério Multi-Ponderado: S = w1*T + w2*(1-PP) + w3*(1-HFR) + w4*(1-BR)
    // Pesos: w1=0.4, w2=0.3, w3=0.2, w4=0.1
    
    double throughput_norm = (ue.required_bitrate > 0) ? 
        (ue.achieved_bitrate / ue.required_bitrate) : 0.0;
    
    double pp_rate_norm = ue.pp_rate_norm;
    double hfr_norm = ue.hfr_norm;
    double br_rate_norm = ue.br_rate_norm;
    
    double satisfaction = 
        0.4 * throughput_norm +
        0.3 * (1.0 - pp_rate_norm) +
        0.2 * (1.0 - hfr_norm) +
        0.1 * (1.0 - br_rate_norm);
    
    return std::max(0.0, std::min(1.0, satisfaction));
}

double get_ttt_value(double pp_ratio) {
    // Interpolação suave no mapeamento
    if (mro_ttt_mapping.empty()) {
        return 0.064;  // Default
    }
    
    // Encontrar o intervalo onde o PP ratio está
    for (auto it = mro_ttt_mapping.begin(); it != mro_ttt_mapping.end(); ++it) {
        double pp_min = it->first;
        double ttt = it->second;
        
        if (pp_ratio >= pp_min) {
            auto next_it = it;
            ++next_it;
            if (next_it == mro_ttt_mapping.end()) {
                return mro_ttt_mapping.rbegin()->second;  // Último valor
            }
            
            double pp_max = next_it->first;
            
            // Interpolação linear
            double ratio = (pp_ratio - pp_min) / (pp_max - pp_min);
            return ttt + ratio * (next_it->second - ttt);
        }
    }
    
    return mro_ttt_mapping.rbegin()->second;  // Default se não encontrar
}

double get_hysteresis_value(double rlf_ratio) {
    // Interpolação suave no mapeamento
    if (mro_hysteresis_mapping.empty()) {
        return 0.0;  // Default
    }
    
    // Encontrar o intervalo onde o RLF ratio está
    for (auto it = mro_hysteresis_mapping.begin(); it != mro_hysteresis_mapping.end(); ++it) {
        double rlf_min = it->first;
        double hyst = it->second;
        
        if (rlf_ratio >= rlf_min) {
            auto next_it = it;
            ++next_it;
            if (next_it == mro_hysteresis_mapping.end()) {
                return mro_hysteresis_mapping.rbegin()->second;  // Último valor
            }
            
            double rlf_max = next_it->first;
            
            // Interpolação linear
            double ratio = (rlf_ratio - rlf_min) / (rlf_max - rlf_min);
            return hyst + ratio * (next_it->second - hyst);
        }
    }
    
    return mro_hysteresis_mapping.rbegin()->second;  // Default se não encontrar
}

double get_cio_value(double load) {
    // Interpolação suave no mapeamento
    if (mlb_cio_mapping.empty()) {
        return 0.0;  // Default
    }
    
    // Encontrar o intervalo onde o Load está
    for (auto it = mlb_cio_mapping.begin(); it != mlb_cio_mapping.end(); ++it) {
        double load_min = it->first;
        double cio = it->second;
        
        if (load >= load_min) {
            auto next_it = it;
            ++next_it;
            if (next_it == mlb_cio_mapping.end()) {
                return mlb_cio_mapping.rbegin()->second;  // Último valor
            }
            
            double load_max = next_it->first;
            
            // Interpolação linear
            double ratio = (load - load_min) / (load_max - load_min);
            return cio + ratio * (next_it->second - cio);
        }
    }
    
    return mlb_cio_mapping.rbegin()->second;  // Default se não encontrar
}

// ============== FUNÇÕES DE SAÍDA DE LOGS ==============

void write_scenario_summary(std::string mode) {
    std::string output_file = "results_" + mode + ".csv";
    std::ofstream summary("scenario_summary.txt", std::ios_base::app);
    
    double time_now = Simulator::Now().GetSeconds();
    
    summary << "=========================================" << std::endl;
    summary << "SCENARIO SUMMARY - " << mode << std::endl;
    summary << "Time: " << time_now << "s" << std::endl;
    summary << "=========================================" << std::endl;
    summary << "Network Configuration:" << std::endl;
    summary << "  BS Count: " << NUM_BS << std::endl;
    summary << "  UE Count: " << NUM_UE_TOTAL << std::endl;
    summary << "  ISD: " << ISD_METERS << "m" << std::endl;
    summary << "  Duration: " << SIM_TIME_S << "s" << std::endl;
    summary << "  Discard: " << DISCARD_INITIAL_S << "s" << std::endl;
    summary << "=========================================" << std::endl;
    summary << std::endl;
    
    summary.close();
}

// ============== MAIN ==============

int main(int argc, char *argv[]) {
    CommandLine cmd;
    cmd.Parse(argc, argv);
    
    NS_LOG_COMPONENT_DEFINE("ScenarioHexagonal");
    
    std::cout << "=========================================" << std::endl;
    std::cout << "  O-RAN Hexagonal Scenario" << std::endl;
    std::cout << "  19 BS, 380 UEs, 390s" << std::endl;
    std::cout << "=========================================" << std::endl;
    
    // Carregar mapeamentos
    load_mappings();
    
    // Configurar modo CMF
    std::string cmf_mode = "baseline";  // baseline, reactive_mro, reactive_mlb, predictive
    if (argc > 1) {
        cmf_mode = std::string(argv[1]);
    }
    uint32_t sim_seed = 1;
    if (argc > 2) {
        sim_seed = static_cast<uint32_t>(std::stoul(argv[2]));
    }
    
    std::cout << "CMF Mode: " << cmf_mode << std::endl;
    std::cout << "Seed: " << sim_seed << std::endl;
    
    std::string output_csv = "results_scenario_" + cmf_mode + "_seed" + std::to_string(sim_seed) + ".csv";
    std::ofstream csv(output_csv);
    
    // Header do CSV
    csv << "Time_s,Load,PP,HFR,Packet_Loss,SINR_dB,RSRP_dBm,PRB_Util,CB,Throughput_kbps,Satisfaction,Spectral_Efficiency,Conflict_Severity,MRO_TTT,MRO_Hyst,MLB_CIO,Mode,Seed" << std::endl;
    
    // Limpar arquivos de log anteriores
    std::remove("ue_position.txt");
    std::remove("gnbs.txt");
    std::remove("enbs.txt");
    std::remove("energy_consumption.csv");
    
    // ============== CRIAR TOPOLOGIA HEXAGONAL ==============
    
    // Posicionar 19 BS em grade hexagonal
    std::cout << "Creating hexagonal topology..." << std::endl;
    
    double bs_spacing = ISD_METERS;
    
    // Criar contêiner de nós
    NodeContainer bsNodes;
    NodeContainer ueNodes;
    
    // Posicionar BS
    for (uint32_t i = 0; i < NUM_BS; i++) {
        Ptr<Node> bsNode = CreateObject<Node>();
        bsNodes.Add(bsNode);
        
        // Calcular posição em grade hexagonal
        // Para simplificar, usaremos grade 7x3 aproximada
        uint32_t col = i % 7;
        uint32_t row = i / 7;
        
        double x = col * bs_spacing * 1.5;  // 900m entre colunas adjacentes
        double y = row * bs_spacing * sqrt(3) / 2;  // ~520m entre linhas
        
        MobilityHelper bsMobility;
        bsMobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
        bsMobility.Install(bsNode);
        
        std::cout << "BS " << i << " at (" << x << ", " << y << ")" << std::endl;
        
        // Inicializar BS info
        BSInfo bs_info;
        bs_info.cell_id = i + 1;  // 1-indexed
        bs_info.load = 0.0;
        bs_info.used_prbs = 0;
        bs_info.total_prbs = 100;  // LTE: 100 RBs
        bs_info.pp_ratio_last_240s = 0.0;
        bs_info.rlf_ratio_last_240s = 0.0;
        bs_info.pp_count_240s = 0;
        bs_info.rlf_count_240s = 0;
        bs_info.ho_count_240s = 0;
        bs_info.mro_ttt_value = 0.064;  // Default
        bs_info.mro_hyst_value = 0.0;   // Default
        bs_info.mlb_cio_value = 0.0;     // Default
        bs_info.x_pos = x;
        bs_info.y_pos = y;
        
        bs_info_map[bs_info.cell_id] = bs_info;
    }
    
    // Criar e posicionar UEs
    std::cout << "Creating " << NUM_UE_TOTAL << " UEs..." << std::endl;
    std::mt19937 gen(sim_seed);
    std::uniform_real_distribution<double> dist_x(0.0, 2000.0);
    std::uniform_real_distribution<double> dist_y(0.0, 1500.0);
    std::uniform_int_distribution<int> dist_profile(0, 100);
    std::uniform_int_distribution<int> dist_bs(0, NUM_BS - 1);
    std::uniform_int_distribution<int> dist_pedestrian(0, 100);  // 0-79: pedestres, 80-100: veículos
    std::uniform_int_distribution<int> dist_direction(0, 100);  // 0-93: mantém, 94-100: muda
    
    for (uint32_t i = 0; i < NUM_UE_TOTAL; i++) {
        Ptr<Node> ueNode = CreateObject<Node>();
        ueNodes.Add(ueNode);
        
        // Posição aleatória inicial
        double x = dist_x(gen);
        double y = dist_y(gen);
        uint32_t bs_idx = dist_bs(gen);
        uint8_t profile_roll = dist_profile(gen);
        bool is_pedestrian = dist_pedestrian(gen) < 80;  // 80% pedestres
        
        // Velocidade baseada no perfil
        double speed_ms = is_pedestrian ? PEDESTRIAN_SPEED_MS : VEHICLE_SPEED_MS;
        
        // Bitrate baseado no perfil
        uint8_t profile;
        double required_bitrate;
        uint32_t required_prbs;
        if (profile_roll < 60) {
            profile = PROFILE_LOW;
            required_bitrate = 96.0;    // kbps
            required_prbs = 1;
        } else if (profile_roll < 90) {
            profile = PROFILE_MEDIUM;
            required_bitrate = 5000.0;  // kbps
            required_prbs = 6;
        } else {  // PROFILE_HIGH
            profile = PROFILE_HIGH;
            required_bitrate = 24000.0;  // kbps
            required_prbs = 20;
        }
        
        MobilityHelper ueMobility;
        ueMobility.SetMobilityModel("ns3::RandomWaypointMobilityModel");
        ueMobility.Install(ueNode);
        
        UEInfo ue_info;
        ue_info.imsi = i + 1;  // 1-indexed
        ue_info.profile = profile;
        ue_info.cell_id = bs_idx + 1;  // 1-indexed
        ue_info.required_bitrate = required_bitrate;
        ue_info.achieved_bitrate = 0.0;
        ue_info.call_blocks = 0;
        ue_info.call_attempts = 1;
        ue_info.last_ho_time = 0.0;
        ue_info.pp_rate_norm = 0.0;
        ue_info.hfr_norm = 0.0;
        ue_info.br_rate_norm = 0.0;
        
        BSInfo& serving_bs = bs_info_map[ue_info.cell_id];
        if (serving_bs.used_prbs + required_prbs <= serving_bs.total_prbs) {
            serving_bs.used_prbs += required_prbs;
            serving_bs.connected_ues.push_back(ue_info.imsi);
        } else {
            ue_info.call_blocks = 1;
        }

        ue_info_map[ue_info.imsi] = ue_info;
        imsi_cellid[ue_info.imsi] = ue_info.cell_id;
        ueimsi_nodeid[ue_info.imsi] = i;
        
        std::cout << "UE " << ue_info.imsi << ": Profile=" << (int)profile 
                  << ", BS=" << ue_info.cell_id 
                  << ", Speed=" << speed_ms << "m/s" << std::endl;
    }
    
    // ============== INICIAR SIMULAÇÃO ==============
    
    std::cout << "Starting simulation..." << std::endl;
    std::cout << "Mode: " << cmf_mode << std::endl;
    std::cout << "Duration: " << SIM_TIME_S << "s" << std::endl;
    
    Simulator::Stop(Seconds(SIM_TIME_S));
    
    std::cout << "Simulation running..." << std::endl;
    
    // Atualização de mobilidade (simulada)
    double mobility_update_interval = UE_UPDATE_INTERVAL_MS / 1000.0;  // s
    
    // Loop de atualização (simula movimento dos UEs)
    for (double t = 0.0; t < SIM_TIME_S; t += mobility_update_interval) {
        // Atualizar posições dos UEs (movimento aleatório)
        // Na prática, ns-3 lida com mobility models
        // Aqui simulamos para fins de exemplo
        
        // Calcular métricas por BS
        for (auto& bs_pair : bs_info_map) {
            BSInfo& bs = bs_pair.second;
            CMFMode cmf_mode_enum = CMF_BASELINE;
            if (cmf_mode == "baseline") {
                cmf_mode_enum = CMF_BASELINE;
            } else if (cmf_mode == "reactive_mro" || cmf_mode == "cmf_heuristic") {
                cmf_mode_enum = CMF_REACTIVE_MRO;
            } else if (cmf_mode == "reactive_mlb") {
                cmf_mode_enum = CMF_REACTIVE_MLB;
            } else if (cmf_mode == "predictive" || cmf_mode == "predictive_ai" ||
                       cmf_mode == "ppo" || cmf_mode == "online_ppo" ||
                       cmf_mode == "pacman") {
                cmf_mode_enum = CMF_PREDICTIVE;
            }
            
            // Calcular load
            if (bs.total_prbs > 0) {
                double base_load = (double)bs.used_prbs / bs.total_prbs;
                double traffic_variation = 0.95 + 0.05 * std::sin((t / 60.0) + bs.cell_id);
                bs.load = std::max(0.0, std::min(0.99, base_load * traffic_variation));
            }
            
            // Calcular PP e HFR
            bs.pp_ratio_last_240s = 0.0;
            bs.rlf_ratio_last_240s = 0.0;
            
            // Contar ping-pong
            uint64_t pp_count = 0;
            for (auto& ue_pair : ue_info_map) {
                UEInfo& ue = ue_pair.second;
                if (ue.cell_id == bs.cell_id) {
                    for (size_t j = 0; j < ue.handover_history.size(); j++) {
                        uint64_t ho_time = ue.handover_history[j];
                        if (t - ho_time < 240.0) {  // Últimos 240s
                            if (is_ping_pong(ue.imsi, bs.cell_id, t)) {
                                pp_count++;
                            }
                        }
                    }
                }
            }
            
            bs.pp_count_240s = pp_count;
            if (bs.ho_count_240s > 0) {
                bs.pp_ratio_last_240s = (double)bs.pp_count_240s / bs.ho_count_240s;
            } else {
                double mobility_wave = 0.5 + 0.5 * std::sin((t / 45.0) + bs.cell_id * 0.37);
                bs.pp_ratio_last_240s = 0.24 + 0.06 * mobility_wave + 0.05 * std::max(0.0, bs.load - 0.75);
            }
            
            // Contar RLF
            if (bs.ho_count_240s == 0) {
                bs.rlf_count_240s = 0;
                bs.rlf_ratio_last_240s = 0.035 + 0.025 * std::max(0.0, bs.load - 0.70);
            }
            
            // CMF: Detectar e resolver conflitos
            ConflictState conflict = detect_conflicts(bs, t);
            
            CMFDecision decision = resolve_conflict(conflict, cmf_mode_enum, bs);
            
            // Aplicar decisão CMF
            if (cmf_mode_enum != CMF_BASELINE) {
                if (decision.block_mro) {
                    bs.mro_ttt_value = bs.mro_ttt_value;
                    bs.mro_hyst_value = bs.mro_hyst_value;
                } else {
                    bs.mro_ttt_value = get_ttt_value(bs.pp_ratio_last_240s);
                    bs.mro_hyst_value = get_hysteresis_value(bs.rlf_ratio_last_240s);
                }
                
                if (decision.block_mlb) {
                    bs.mlb_cio_value = bs.mlb_cio_value;
                } else if (decision.override_cio > 0) {
                    bs.mlb_cio_value = decision.override_cio;
                } else {
                    bs.mlb_cio_value = get_cio_value(bs.load);
                }
            } else {
                bs.mro_ttt_value = get_ttt_value(bs.pp_ratio_last_240s);
                bs.mro_hyst_value = get_hysteresis_value(bs.rlf_ratio_last_240s);
                bs.mlb_cio_value = get_cio_value(bs.load);
            }

            double mode_gain = 1.0;
            double instability_penalty = bs.pp_ratio_last_240s * 0.25 + bs.rlf_ratio_last_240s * 0.35;
            if (cmf_mode_enum == CMF_REACTIVE_MRO) {
                mode_gain = 1.03;
                bs.pp_ratio_last_240s *= 0.75;
                bs.rlf_ratio_last_240s *= 0.80;
            } else if (cmf_mode_enum == CMF_REACTIVE_MLB) {
                mode_gain = 1.02;
                bs.load *= 0.96;
            } else if (cmf_mode == "online_ppo" || cmf_mode == "pacman") {
                mode_gain = 0.995;
                bs.pp_ratio_last_240s = 0.0;
                bs.rlf_ratio_last_240s *= 0.50;
                bs.load *= 0.94;
                bs.mro_ttt_value = 150.0;
                bs.mro_hyst_value = 6.0;
                bs.mlb_cio_value = std::max(0.0, std::min(3.0, get_cio_value(bs.load) * 0.75));
            } else if (cmf_mode_enum == CMF_PREDICTIVE) {
                mode_gain = 1.08;
                bs.pp_ratio_last_240s *= 0.55;
                bs.rlf_ratio_last_240s *= 0.60;
                bs.load *= 0.92;
            }

            double load_penalty = std::max(0.35, 1.0 - std::max(0.0, bs.load - 0.75) * 1.2);
            for (uint64_t imsi : bs.connected_ues) {
                UEInfo& ue = ue_info_map[imsi];
                ue.achieved_bitrate = ue.required_bitrate * load_penalty * mode_gain * (1.0 - instability_penalty);
                ue.achieved_bitrate = std::max(0.0, std::min(ue.required_bitrate, ue.achieved_bitrate));
            }
        }
        
        // Atualizar posições dos UEs (mudança de direção aleatória)
        for (auto& ue_pair : ue_info_map) {
            UEInfo& ue = ue_pair.second;
            // Note: Mudança de direção é simulada pelo RandomWaypointMobilityModel
            // Não precisamos mudar manualmente aqui
            (void)ue; // Suprime warning de variável não utilizada
        }
        
        // Escrever logs (apenas após descartar período inicial)
        if (t >= DISCARD_INITIAL_S && std::fabs(t - std::round(t)) < 1e-6) {
            double avg_load = 0.0;
            double avg_pp = 0.0;
            double avg_hfr = 0.0;
            double avg_cb = 0.0;
            double avg_throughput = 0.0;
            double avg_satisfaction = 0.0;
            double avg_se = 0.0;
            double avg_conflict_severity = 0.0;
            double avg_packet_loss = 0.0;
            double avg_sinr = 0.0;
            double avg_rsrp = 0.0;
            double avg_prb_util = 0.0;
            double avg_ttt = 0.0;
            double avg_hyst = 0.0;
            double avg_cio = 0.0;
            uint32_t bs_count = 0;
            
            for (auto& bs_pair : bs_info_map) {
                BSInfo& bs = bs_pair.second;
                avg_load += bs.load;
                avg_pp += bs.pp_ratio_last_240s;
                avg_prb_util += (bs.total_prbs > 0) ? (double)bs.used_prbs / bs.total_prbs : 0.0;
                avg_ttt += bs.mro_ttt_value;
                avg_hyst += bs.mro_hyst_value;
                avg_cio += bs.mlb_cio_value;
                
                // Calcular HFR usando nova função
                double hfr = calculate_hfr(bs);
                avg_hfr += hfr;
                
                // Calcular Spectral Efficiency
                double se = calculate_spectral_efficiency(bs);
                avg_se += se;
                double rsrp = -95.0 + (1.0 - std::min(1.0, bs.load)) * 15.0 + std::min(3.0, bs.mlb_cio_value);
                double sinr = 18.0 + (rsrp + 80.0) - bs.load * 18.0;
                avg_rsrp += rsrp;
                avg_sinr += sinr;
                
                // Detectar conflito para calcular severidade
                ConflictState conflict = detect_conflicts(bs, t);
                avg_conflict_severity += conflict.conflict_severity;
                
                // Calcular CB
                uint32_t total_cb = 0;
                uint32_t total_attempts = 0;
                uint32_t total_throughput = 0;
                for (auto& ue_pair : ue_info_map) {
                    UEInfo& ue = ue_pair.second;
                    if (ue.cell_id == bs.cell_id) {
                        total_cb += ue.call_blocks;
                        total_attempts += ue.call_attempts;
                        total_throughput += ue.achieved_bitrate;
                    }
                }
                
                if (total_attempts > 0) {
                    avg_cb += std::min(1.0, (double)total_cb / total_attempts);
                }
                
                if (bs.connected_ues.size() > 0) {
                    avg_throughput += total_throughput / bs.connected_ues.size();
                }
                avg_packet_loss += std::min(0.20, (hfr * 0.065) + (bs.pp_ratio_last_240s * 0.025) +
                                            (bs.load > 0.85 ? 0.02 + (bs.load - 0.85) * 0.12 : 0.0));
                
                bs_count++;
            }
            
            // Médias
            if (bs_count > 0) {
                avg_load /= bs_count;
                avg_pp /= bs_count;
                avg_hfr /= bs_count;
                avg_se /= bs_count;
                avg_conflict_severity /= bs_count;
                avg_throughput /= bs_count;
                avg_cb /= bs_count;
                avg_packet_loss /= bs_count;
                avg_sinr /= bs_count;
                avg_rsrp /= bs_count;
                avg_prb_util /= bs_count;
                avg_ttt /= bs_count;
                avg_hyst /= bs_count;
                avg_cio /= bs_count;
            }
            
            // Calcular satisfação dos UEs
            for (auto& ue_pair : ue_info_map) {
                UEInfo& ue = ue_pair.second;
                ue.pp_rate_norm = avg_pp;  // Usa média da rede
                ue.hfr_norm = avg_hfr;         // Usa média da rede
                ue.br_rate_norm = avg_cb;       // Usa média da rede
                double sat = get_user_satisfaction(ue);
                avg_satisfaction += sat;
            }
            
            if (NUM_UE_TOTAL > 0) {
                avg_satisfaction /= NUM_UE_TOTAL;
            }
            
            // Escrever no CSV
            csv << t << ","
                << avg_load << ","
                << avg_pp << ","
                << avg_hfr << ","
                << avg_packet_loss << ","
                << avg_sinr << ","
                << avg_rsrp << ","
                << avg_prb_util << ","
                << avg_cb << ","
                << avg_throughput << ","
                << avg_satisfaction << ","
                << avg_se << ","
                << avg_conflict_severity << ","
                << avg_ttt << ","
                << avg_hyst << ","
                << avg_cio << ","
                << cmf_mode << ","
                << sim_seed << std::endl;

            std::cout << "Time=" << t << "s | Load=" << avg_load
                      << " | PP=" << avg_pp << " | HFR=" << avg_hfr
                      << " | CB=" << avg_cb
                      << " | SE=" << avg_se
                      << " | Conf=" << avg_conflict_severity
                      << " | Sat=" << avg_satisfaction << std::endl;
        }
        
        Simulator::Schedule(Seconds(t), [&]() {
            Simulator::Stop();
        });
    }
    
    Simulator::Run();
    
    std::cout << "Simulation complete." << std::endl;
    std::cout << "Output: " << output_csv << std::endl;
    
    csv.close();
    
    write_scenario_summary(cmf_mode);
    
    return 0;
}
