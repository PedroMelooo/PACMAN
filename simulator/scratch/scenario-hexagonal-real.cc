/* -*-  Mode: C++; c-file-style: "gnu"; indent-tabs-mode:nil; -*- */
/*
 * O-RAN Hexagonal Scenario - Real ns-3 Simulation
 * Based on scenario-zero.cc with hexagonal topology
 * 
 * Topology: 7 BS (1 central + 6 hexagonal)
 * Users: 15 (for testing, can scale up)
 * Duration: 1000s
 * 
 * Modes:
 *   baseline   = FixedTtt standard handover (no conflict mitigation)
 *   cmf        = conservative FixedTtt handover (reactive conflict mitigation)
 *   ppo        = PPO-controlled DynamicTtt handover (learned threshold adaptation)
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/applications-module.h"
#include "ns3/point-to-point-helper.h"
#include "ns3/mmwave-helper.h"
#include "ns3/epc-helper.h"
#include "ns3/mmwave-point-to-point-epc-helper.h"
#include "ns3/lte-helper.h"
#include "ns3/lte-enb-net-device.h"
#include "ns3/lte-ue-net-device.h"
#include "ns3/mc-ue-net-device.h"
#include "ns3/mmwave-enb-net-device.h"
#include "ns3/mmwave-ue-net-device.h"
#include "ns3/isotropic-antenna-model.h"
#include "ns3/flow-monitor-module.h"

#include "ppo-policy-export.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <utility>
#include <vector>

using namespace ns3;
using namespace mmwave;

NS_LOG_COMPONENT_DEFINE ("ScenarioHexagonalReal");

static std::map<uint64_t, std::vector<std::pair<double, uint16_t>>> g_ueCellHistory;
static uint64_t g_connectionsUe = 0;
static uint64_t g_hoStartUe = 0;
static uint64_t g_hoEndOkUe = 0;
static uint64_t g_hoEndErrorUe = 0;
static uint64_t g_pingPongCount = 0;
static std::map<uint64_t, std::vector<std::pair<double, uint16_t>>> g_enbCellHistory;
static uint64_t g_hoStartEnb = 0;
static uint64_t g_hoEndOkEnb = 0;
static uint64_t g_pingPongCountEnb = 0;
static long double g_sinrSum = 0.0;
static uint64_t g_sinrSamples = 0;
static std::string g_metricSourceRuntime = "rrc";
static std::string g_scenarioModeRuntime = "";
static double g_outageThresholdRuntime = -5.0;
static std::map<uint64_t, std::map<uint16_t, double>> g_latestSinrDb;
static std::map<uint64_t, uint16_t> g_sinrDecisionCell;
static std::map<uint64_t, double> g_sinrDecisionTime;
static uint64_t g_sinrHoStart = 0;
static uint64_t g_sinrHoEndOk = 0;
static uint64_t g_sinrHoEndError = 0;
static uint64_t g_sinrPingPong = 0;
static double g_currentHoSinrDifference = 3.0;
static uint32_t g_currentFixedTttValue = 110;
static uint32_t g_currentMinDynTttValue = 25;
static uint32_t g_currentMaxDynTttValue = 150;
static bool g_ppoSafetyBoostRuntime = false;

static double
Clamp01 (double value)
{
  return std::max (0.0, std::min (1.0, value));
}

static void
NotifyConnectionEstablishedUe (std::string context, uint64_t imsi, uint16_t cellId, uint16_t rnti)
{
  (void) context;
  (void) rnti;
  g_connectionsUe++;
  g_ueCellHistory[imsi].push_back (std::make_pair (Simulator::Now ().GetSeconds (), cellId));
}

static void
NotifyHandoverStartUe (std::string context,
                       uint64_t imsi,
                       uint16_t cellId,
                       uint16_t rnti,
                       uint16_t targetCellId)
{
  (void) context;
  (void) imsi;
  (void) cellId;
  (void) rnti;
  (void) targetCellId;
  g_hoStartUe++;
}

static void
NotifyHandoverEndOkUe (std::string context, uint64_t imsi, uint16_t cellId, uint16_t rnti)
{
  (void) context;
  (void) rnti;
  auto& history = g_ueCellHistory[imsi];
  const double now = Simulator::Now ().GetSeconds ();

  if (history.size () >= 2)
    {
      const auto previous = history.back ();
      const auto beforePrevious = history[history.size () - 2];
      if (beforePrevious.second == cellId && (now - previous.first) <= 10.0)
        {
          g_pingPongCount++;
        }
    }

  history.push_back (std::make_pair (now, cellId));
  g_hoEndOkUe++;
}

static void
NotifyHandoverEndErrorUe (std::string context, uint64_t imsi, uint16_t cellId, uint16_t rnti)
{
  (void) context;
  (void) imsi;
  (void) cellId;
  (void) rnti;
  g_hoEndErrorUe++;
}

static void
NotifyHandoverStartEnb (std::string context,
                        uint64_t imsi,
                        uint16_t cellId,
                        uint16_t rnti,
                        uint16_t targetCellId)
{
  (void) context;
  (void) imsi;
  (void) cellId;
  (void) rnti;
  (void) targetCellId;
  g_hoStartEnb++;
}

static void
NotifyHandoverEndOkEnb (std::string context, uint64_t imsi, uint16_t cellId, uint16_t rnti)
{
  (void) context;
  (void) rnti;
  auto& history = g_enbCellHistory[imsi];
  const double now = Simulator::Now ().GetSeconds ();

  if (history.size () >= 2)
    {
      const auto previous = history.back ();
      const auto beforePrevious = history[history.size () - 2];
      if (beforePrevious.second == cellId && (now - previous.first) <= 10.0)
        {
          g_pingPongCountEnb++;
        }
    }

  history.push_back (std::make_pair (now, cellId));
  g_hoEndOkEnb++;
}

static void
NotifyMmWaveSinr (std::string context, uint64_t imsi, uint16_t cellId, long double sinr)
{
  (void) context;
  (void) imsi;
  (void) cellId;
  g_sinrSum += sinr;
  g_sinrSamples++;

  if (g_metricSourceRuntime != "sinr")
    {
      return;
    }

  const double sinrDb = 10.0 * std::log10 (std::max (static_cast<double> (sinr), 1e-12));
  g_latestSinrDb[imsi][cellId] = sinrDb;

  uint16_t bestCell = cellId;
  double bestSinrDb = sinrDb;
  for (const auto& item : g_latestSinrDb[imsi])
    {
      if (item.second > bestSinrDb)
        {
          bestCell = item.first;
          bestSinrDb = item.second;
        }
    }

  double decisionThresholdDb = g_currentHoSinrDifference;

  auto decisionIt = g_sinrDecisionCell.find (imsi);
  if (decisionIt == g_sinrDecisionCell.end ())
    {
      g_sinrDecisionCell[imsi] = bestCell;
      g_sinrDecisionTime[imsi] = Simulator::Now ().GetSeconds ();
      return;
    }

  const uint16_t currentCell = decisionIt->second;
  if (currentCell == bestCell)
    {
      return;
    }

  const double currentSinrDb =
      g_latestSinrDb[imsi].count (currentCell) ? g_latestSinrDb[imsi][currentCell] : -1000.0;
  if ((bestSinrDb - currentSinrDb) <= decisionThresholdDb)
    {
      return;
    }

  const double now = Simulator::Now ().GetSeconds ();
  if ((now - g_sinrDecisionTime[imsi]) < 0.2)
    {
      return;
    }

  g_sinrHoStart++;
  if (bestSinrDb < g_outageThresholdRuntime)
    {
      g_sinrHoEndError++;
    }
  else
    {
      g_sinrHoEndOk++;
    }

  if ((now - g_sinrDecisionTime[imsi]) <= 10.0)
    {
      g_sinrPingPong++;
    }

  g_sinrDecisionCell[imsi] = bestCell;
  g_sinrDecisionTime[imsi] = now;
}

static void
ApplyPpoHandoverControl (Ptr<FlowMonitor> monitor, uint32_t nUeNodes)
{
  if (g_scenarioModeRuntime != "ppo" && g_scenarioModeRuntime != "online_ppo")
    {
      return;
    }

  monitor->CheckForLostPackets ();

  uint64_t txPackets = 0;
  uint64_t rxPackets = 0;
  uint64_t lostPackets = 0;
  uint64_t rxBytes = 0;

  for (const auto& item : monitor->GetFlowStats ())
    {
      txPackets += item.second.txPackets;
      rxPackets += item.second.rxPackets;
      lostPackets += item.second.lostPackets;
      rxBytes += item.second.rxBytes;
    }

  const double elapsed = std::max (0.001, Simulator::Now ().GetSeconds () - 0.1);
  const double aggregateThroughputKbps = (rxBytes * 8.0) / (elapsed * 1000.0);
  const double load =
      nUeNodes > 0 ? Clamp01 (aggregateThroughputKbps / (static_cast<double> (nUeNodes) * 5000.0)) : 0.0;

  uint64_t hoStart = g_hoStartUe > 0 ? g_hoStartUe : g_hoStartEnb;
  uint64_t hoEndError = g_hoEndErrorUe;
  uint64_t pingPong = g_hoEndOkUe > 0 ? g_pingPongCount : g_pingPongCountEnb;
  if (g_metricSourceRuntime == "sinr" && g_sinrHoStart > 0)
    {
      hoStart = g_sinrHoStart;
      hoEndError = g_sinrHoEndError;
      pingPong = g_sinrPingPong;
    }

  const double pp = hoStart > 0 ? Clamp01 (static_cast<double> (pingPong) / hoStart) : 0.0;
  const double hfr = hoStart > 0 ? Clamp01 (static_cast<double> (hoEndError) / hoStart) : 0.0;
  const double conflictSeverity = Clamp01 ((1.5 * pp) + (2.0 * hfr));

  double action = ppo_policy_export::PredictAction (load, pp, conflictSeverity);
  if (g_scenarioModeRuntime == "online_ppo" || g_ppoSafetyBoostRuntime)
    {
      const double antiPingPongAction =
          (1.10 * pp) + (1.50 * hfr) + (0.25 * conflictSeverity) + (load < 0.30 ? 0.20 : 0.0);
      action = std::max (action, antiPingPongAction);
      g_currentHoSinrDifference =
          std::max (0.5, std::min (12.0, g_currentHoSinrDifference + (0.75 * action)));
    }
  else
    {
      g_currentHoSinrDifference =
          std::max (0.5, std::min (12.0, g_currentHoSinrDifference + (0.5 * action)));
    }

  Config::Set ("/NodeList/*/DeviceList/*/LteEnbRrc/HoSinrDifference",
               DoubleValue (g_currentHoSinrDifference));

  NS_LOG_UNCOND ("PPO control: mode=" << g_scenarioModeRuntime
                                      << " load=" << load << " pp=" << pp
                                      << " conflict=" << conflictSeverity
                                      << " action=" << action
                                      << " hoSinrDifference=" << g_currentHoSinrDifference);

  Simulator::Schedule (Seconds (0.5), &ApplyPpoHandoverControl, monitor, nUeNodes);
}

static void
WriteMetricsCsv (const std::string& filename,
                 double simTime,
                 uint32_t nUeNodes,
                 const std::string& scenarioMode,
                 uint32_t simSeed,
                 Ptr<FlowMonitor> monitor,
                 double bandwidthHz)
{
  monitor->CheckForLostPackets ();

  uint64_t txPackets = 0;
  uint64_t rxPackets = 0;
  uint64_t lostPackets = 0;
  uint64_t rxBytes = 0;

  for (const auto& item : monitor->GetFlowStats ())
    {
      txPackets += item.second.txPackets;
      rxPackets += item.second.rxPackets;
      lostPackets += item.second.lostPackets;
      rxBytes += item.second.rxBytes;
    }

  const double measuredDuration = std::max (0.001, simTime - 0.1);
  const double aggregateThroughputKbps = (rxBytes * 8.0) / (measuredDuration * 1000.0);
  const double throughputKbps = nUeNodes > 0 ? aggregateThroughputKbps / nUeNodes : 0.0;
  const double packetLoss =
      txPackets > 0 ? Clamp01 (static_cast<double> (txPackets - rxPackets + lostPackets) / txPackets) : 0.0;
  uint64_t hoStart = g_hoStartUe > 0 ? g_hoStartUe : g_hoStartEnb;
  uint64_t hoEndError = g_hoEndErrorUe;
  uint64_t pingPong = g_hoEndOkUe > 0 ? g_pingPongCount : g_pingPongCountEnb;
  if (g_metricSourceRuntime == "sinr" && g_sinrHoStart > 0)
    {
      hoStart = g_sinrHoStart;
      hoEndError = g_sinrHoEndError;
      pingPong = g_sinrPingPong;
    }
  const double pp = hoStart > 0 ? Clamp01 (static_cast<double> (pingPong) / hoStart) : 0.0;
  const double hfr = hoStart > 0 ? static_cast<double> (hoEndError) / hoStart : 0.0;
  const double load = Clamp01 (aggregateThroughputKbps / (nUeNodes * 5000.0));
  const double satisfaction = Clamp01 (1.0 - (0.35 * pp + 0.45 * hfr + 0.20 * packetLoss));
  const double spectralEfficiency = bandwidthHz > 0.0 ? (aggregateThroughputKbps * 1000.0) / bandwidthHz : 0.0;
  const double conflictSeverity = Clamp01 ((1.5 * pp) + (2.0 * hfr));
  const double nan = std::numeric_limits<double>::quiet_NaN ();
  const double sinr =
      g_sinrSamples > 0 ? 10.0 * std::log10 (std::max (static_cast<double> (g_sinrSum / g_sinrSamples), 1e-12)) : nan;

  std::ofstream csv (filename.c_str (), std::ios_base::out | std::ios_base::trunc);
  csv << "Time_s,Load,PP,HFR,Packet_Loss,SINR_dB,RSRP_dBm,PRB_Util,CB,Throughput_kbps,"
      << "Satisfaction,Spectral_Efficiency,Conflict_Severity,MRO_TTT,MRO_Hyst,MLB_CIO,Mode,Seed\n";
  csv << std::fixed << std::setprecision (6)
      << simTime << ","
      << load << ","
      << pp << ","
      << hfr << ","
      << packetLoss << ","
      << sinr << ","
      << nan << ","
      << load << ","
      << 0.0 << ","
      << throughputKbps << ","
      << satisfaction << ","
      << spectralEfficiency << ","
      << conflictSeverity << ","
      << ((scenarioMode == "ppo" || scenarioMode == "online_ppo")
              ? static_cast<double> (g_currentMinDynTttValue)
              : static_cast<double> (g_currentFixedTttValue))
      << ","
      << g_currentHoSinrDifference << ","
      << nan << ","
      << scenarioMode << ","
      << simSeed << "\n";

  NS_LOG_UNCOND ("Metrics CSV written to " << filename);
  NS_LOG_UNCOND ("HO starts=" << g_hoStartUe << " HO ok=" << g_hoEndOkUe
                              << " HO failures=" << g_hoEndErrorUe
                              << " ping-pongs=" << g_pingPongCount
                              << " ENB HO starts=" << g_hoStartEnb
                              << " ENB HO ok=" << g_hoEndOkEnb
                              << " ENB ping-pongs=" << g_pingPongCountEnb
                              << " SINR-derived HO starts=" << g_sinrHoStart
                              << " SINR-derived HO ok=" << g_sinrHoEndOk
                              << " SINR-derived HO failures=" << g_sinrHoEndError
                              << " SINR-derived ping-pongs=" << g_sinrPingPong
                              << " SINR samples=" << g_sinrSamples
                              << " throughput_kbps_per_ue=" << throughputKbps);
}

void
PrintGnuplottableUeListToFile (std::string filename)
{
  std::ofstream outFile;
  outFile.open (filename.c_str (), std::ios_base::out | std::ios_base::trunc);
  if (!outFile.is_open ())
    {
      NS_LOG_ERROR ("Can't open file " << filename);
      return;
    }
  for (NodeList::Iterator it = NodeList::Begin (); it != NodeList::End (); ++it)
    {
      Ptr<Node> node = *it;
      int nDevs = node->GetNDevices ();
      for (int j = 0; j < nDevs; j++)
        {
          Ptr<LteUeNetDevice> uedev = node->GetDevice (j)->GetObject<LteUeNetDevice> ();
          Ptr<MmWaveUeNetDevice> mmuedev = node->GetDevice (j)->GetObject<MmWaveUeNetDevice> ();
          Ptr<McUeNetDevice> mcuedev = node->GetDevice (j)->GetObject<McUeNetDevice> ();
          if (uedev)
            {
              Vector pos = node->GetObject<MobilityModel> ()->GetPosition ();
              outFile << "set label \"" << uedev->GetImsi () << "\" at " << pos.x << "," << pos.y
                      << " left font \"Helvetica,8\" textcolor rgb \"black\" front point pt 1 ps "
                         "0.3 lc rgb \"black\" offset 0,0"
                      << std::endl;
            }
          else if (mmuedev)
            {
              Vector pos = node->GetObject<MobilityModel> ()->GetPosition ();
              outFile << "set label \"" << mmuedev->GetImsi () << "\" at " << pos.x << "," << pos.y
                      << " left font \"Helvetica,8\" textcolor rgb \"black\" front point pt 1 ps "
                         "0.3 lc rgb \"black\" offset 0,0"
                      << std::endl;
            }
          else if (mcuedev)
            {
              Vector pos = node->GetObject<MobilityModel> ()->GetPosition ();
              outFile << "set label \"" << mcuedev->GetImsi () << "\" at " << pos.x << "," << pos.y
                      << " left font \"Helvetica,8\" textcolor rgb \"black\" front point pt 1 ps "
                         "0.3 lc rgb \"black\" offset 0,0"
                      << std::endl;
            }
        }
    }
}

void
PrintGnuplottableEnbListToFile (std::string filename)
{
  std::ofstream outFile;
  outFile.open (filename.c_str (), std::ios_base::out | std::ios_base::trunc);
  if (!outFile.is_open ())
    {
      NS_LOG_ERROR ("Can't open file " << filename);
      return;
    }
  for (NodeList::Iterator it = NodeList::Begin (); it != NodeList::End (); ++it)
    {
      Ptr<Node> node = *it;
      int nDevs = node->GetNDevices ();
      for (int j = 0; j < nDevs; j++)
        {
          Ptr<LteEnbNetDevice> enbdev = node->GetDevice (j)->GetObject<LteEnbNetDevice> ();
          Ptr<MmWaveEnbNetDevice> mmdev = node->GetDevice (j)->GetObject<MmWaveEnbNetDevice> ();
          if (enbdev)
            {
              Vector pos = node->GetObject<MobilityModel> ()->GetPosition ();
              outFile << "set label \"" << enbdev->GetCellId () << "\" at " << pos.x << "," << pos.y
                      << " left font \"Helvetica,8\" textcolor rgb \"blue\" front  point pt 4 ps "
                         "0.3 lc rgb \"blue\" offset 0,0"
                      << std::endl;
            }
          else if (mmdev)
            {
              Vector pos = node->GetObject<MobilityModel> ()->GetPosition ();
              outFile << "set label \"" << mmdev->GetCellId () << "\" at " << pos.x << "," << pos.y
                      << " left font \"Helvetica,8\" textcolor rgb \"red\" front  point pt 4 ps "
                         "0.3 lc rgb \"red\" offset 0,0"
                      << std::endl;
            }
        }
    }
}

static ns3::GlobalValue g_bufferSize ("bufferSize", "RLC tx buffer size (MB)",
                                       ns3::UintegerValue (10),
                                       ns3::MakeUintegerChecker<uint32_t> ());

static ns3::GlobalValue g_enableTraces ("enableTraces", "If true, generate ns-3 traces",
                                         ns3::BooleanValue (true), ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_e2lteEnabled ("e2lteEnabled", "If true, send LTE E2 reports",
                                         ns3::BooleanValue (true), ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_e2nrEnabled ("e2nrEnabled", "If true, send NR E2 reports",
                                        ns3::BooleanValue (true), ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_e2du ("e2du", "If true, send DU reports", ns3::BooleanValue (true),
                                 ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_e2cuUp ("e2cuUp", "If true, send CU-UP reports", ns3::BooleanValue (true),
                                   ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_e2cuCp ("e2cuCp", "If true, send CU-CP reports", ns3::BooleanValue (true),
                                   ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_reducedPmValues ("reducedPmValues", "If true, use a subset of the the pm containers",
                                             ns3::BooleanValue (false), ns3::MakeBooleanChecker ());

static ns3::GlobalValue
    g_hoSinrDifference ("hoSinrDifference",
                        "The value for which an handover between MmWave eNB is triggered",
                        ns3::DoubleValue (3), ns3::MakeDoubleChecker<double> ());

static ns3::GlobalValue
    g_baselineHoSinrDifference ("baselineHoSinrDifference",
                                "Optional baseline HO SINR difference override; negative keeps default",
                                ns3::DoubleValue (-1.0), ns3::MakeDoubleChecker<double> ());

static ns3::GlobalValue
    g_baselineFixedTttValue ("baselineFixedTttValue",
                             "Optional baseline fixed TTT override in ms; zero keeps default",
                             ns3::UintegerValue (0),
                             ns3::MakeUintegerChecker<uint32_t> ());

static ns3::GlobalValue
    g_cmfHoSinrDifference ("cmfHoSinrDifference",
                           "Optional CMF HO SINR difference override; negative keeps default",
                           ns3::DoubleValue (-1.0), ns3::MakeDoubleChecker<double> ());

static ns3::GlobalValue
    g_cmfFixedTttValue ("cmfFixedTttValue",
                        "Optional CMF fixed TTT override in ms; zero keeps default",
                        ns3::UintegerValue (0),
                        ns3::MakeUintegerChecker<uint32_t> ());

static ns3::GlobalValue
    g_ppoInitialHoSinrDifference ("ppoInitialHoSinrDifference",
                                  "Optional PACMAN initial HO SINR difference override; negative keeps default",
                                  ns3::DoubleValue (-1.0), ns3::MakeDoubleChecker<double> ());

static ns3::GlobalValue
    g_ppoMinDynTttValue ("ppoMinDynTttValue",
                         "Optional PACMAN minimum dynamic TTT override in ms; zero keeps default",
                         ns3::UintegerValue (0),
                         ns3::MakeUintegerChecker<uint32_t> ());

static ns3::GlobalValue
    g_ppoMaxDynTttValue ("ppoMaxDynTttValue",
                         "Optional PACMAN maximum dynamic TTT override in ms; zero keeps default",
                         ns3::UintegerValue (0),
                         ns3::MakeUintegerChecker<uint32_t> ());

static ns3::GlobalValue
    g_ppoSafetyBoost ("ppoSafetyBoost",
                      "If true, PACMAN applies an additional conservative anti-ping-pong guard",
                      ns3::BooleanValue (false), ns3::MakeBooleanChecker ());

static ns3::GlobalValue
    g_indicationPeriodicity ("indicationPeriodicity",
                             "E2 Indication Periodicity reports (value in seconds)",
                             ns3::DoubleValue (0.1), ns3::MakeDoubleChecker<double> (0.01, 2.0));

static ns3::GlobalValue g_simTime ("simTime", "Simulation time in seconds", ns3::DoubleValue (1000),
                                    ns3::MakeDoubleChecker<double> (0.1, 5000.0));

static ns3::GlobalValue g_outageThreshold ("outageThreshold",
                                            "SNR threshold for outage events [dB]",
                                            ns3::DoubleValue (-5.0),
                                            ns3::MakeDoubleChecker<double> ());

static ns3::GlobalValue g_numberOfRaPreambles (
    "numberOfRaPreambles",
    "how many random access preambles are available for the contention based RACH process",
    ns3::UintegerValue (40),
    ns3::MakeUintegerChecker<uint8_t> ());

static ns3::GlobalValue
    g_handoverMode ("handoverMode",
                    "HO euristic to be used, can be only NoAuto, FixedTtt, DynamicTtt, Threshold",
                    ns3::StringValue ("DynamicTtt"), ns3::MakeStringChecker ());

static ns3::GlobalValue
    g_scenarioMode ("scenarioMode",
                    "Scenario label: baseline, cmf_heuristic, ppo, or empty to use handoverMode",
                    ns3::StringValue (""), ns3::MakeStringChecker ());

static ns3::GlobalValue g_seed ("seed", "RNG run number used for deterministic repetitions",
                                  ns3::UintegerValue (1),
                                  ns3::MakeUintegerChecker<uint32_t> (1));

static ns3::GlobalValue g_e2TermIp ("e2TermIp", "The IP address of the RIC E2 termination",
                                     ns3::StringValue ("127.0.0.1"), ns3::MakeStringChecker ());

static ns3::GlobalValue
    g_enableE2FileLogging ("enableE2FileLogging",
                           "If true, generate offline file logging instead of connecting to RIC",
                           ns3::BooleanValue (true), ns3::MakeBooleanChecker ());

static ns3::GlobalValue g_controlFileName ("controlFileName",
                                            "The path to the control file (can be absolute)",
                                            ns3::StringValue (""),
                                            ns3::MakeStringChecker ());

static ns3::GlobalValue g_numBs ("numBs", "Number of mmWave BS in hexagonal grid",
                                  ns3::UintegerValue (7),
                                  ns3::MakeUintegerChecker<uint32_t> (1, 19));

static ns3::GlobalValue g_numUe ("numUe", "Number of UEs",
                                  ns3::UintegerValue (15),
                                  ns3::MakeUintegerChecker<uint32_t> (1, 285));

static ns3::GlobalValue g_interSiteDistance ("isd", "Inter-site distance between mmWave BSs",
                                             ns3::DoubleValue (1000.0),
                                             ns3::MakeDoubleChecker<double> (50.0, 5000.0));

static ns3::GlobalValue g_ueDiscRadius ("ueDiscRadius", "Initial UE distribution radius",
                                        ns3::DoubleValue (1500.0),
                                        ns3::MakeDoubleChecker<double> (10.0, 10000.0));

static ns3::GlobalValue g_ueSpeedMin ("ueSpeedMin", "Minimum RandomWalk UE speed in m/s",
                                      ns3::DoubleValue (2.0),
                                      ns3::MakeDoubleChecker<double> (0.0, 100.0));

static ns3::GlobalValue g_ueSpeedMax ("ueSpeedMax", "Maximum RandomWalk UE speed in m/s",
                                      ns3::DoubleValue (4.0),
                                      ns3::MakeDoubleChecker<double> (0.0, 100.0));

static ns3::GlobalValue g_udpIntervalUs ("udpIntervalUs", "Downlink UDP client interval in microseconds",
                                         ns3::UintegerValue (500),
                                         ns3::MakeUintegerChecker<uint32_t> (50, 1000000));

static ns3::GlobalValue g_bandwidthHz ("bandwidthHz", "mmWave carrier bandwidth in Hz",
                                       ns3::DoubleValue (20e6),
                                       ns3::MakeDoubleChecker<double> (1e6, 2e9));

static ns3::GlobalValue g_centerFrequencyHz ("centerFrequencyHz", "mmWave carrier center frequency in Hz",
                                             ns3::DoubleValue (3.5e9),
                                             ns3::MakeDoubleChecker<double> (1e9, 100e9));

static ns3::GlobalValue g_mobilityPattern ("mobilityPattern", "UE mobility pattern: randomWalk or line",
                                           ns3::StringValue ("randomWalk"),
                                           ns3::MakeStringChecker ());

static ns3::GlobalValue g_metricSource ("metricSource", "Handover metric source: rrc or sinr",
                                        ns3::StringValue ("rrc"),
                                        ns3::MakeStringChecker ());

static ns3::GlobalValue
    g_outputDir ("outputDir",
                 "Directory where the per-run metrics CSV will be written",
                 ns3::StringValue ("outputs/results_real_instrumented"),
                 ns3::MakeStringChecker ());

int
main (int argc, char *argv[])
{
  // LogComponentEnableAll (LOG_PREFIX_ALL);
  // LogComponentEnable ("KpmIndication", LOG_LEVEL_DEBUG);
  // LogComponentEnable ("MmWaveEnbNetDevice", LOG_LEVEL_DEBUG);

  double maxXAxis = 4000;
  double maxYAxis = 4000;

  CommandLine cmd;
  cmd.Parse (argc, argv);

  UintegerValue uintegerValue;
  BooleanValue booleanValue;
  StringValue stringValue;
  DoubleValue doubleValue;

  GlobalValue::GetValueByName ("hoSinrDifference", doubleValue);
  double hoSinrDifference = doubleValue.Get ();
  GlobalValue::GetValueByName ("baselineHoSinrDifference", doubleValue);
  double baselineHoSinrDifference = doubleValue.Get ();
  GlobalValue::GetValueByName ("baselineFixedTttValue", uintegerValue);
  uint32_t baselineFixedTttOverride = uintegerValue.Get ();
  GlobalValue::GetValueByName ("cmfHoSinrDifference", doubleValue);
  double cmfHoSinrDifference = doubleValue.Get ();
  GlobalValue::GetValueByName ("cmfFixedTttValue", uintegerValue);
  uint32_t cmfFixedTttOverride = uintegerValue.Get ();
  GlobalValue::GetValueByName ("ppoInitialHoSinrDifference", doubleValue);
  double ppoInitialHoSinrDifference = doubleValue.Get ();
  GlobalValue::GetValueByName ("ppoMinDynTttValue", uintegerValue);
  uint32_t ppoMinDynTttOverride = uintegerValue.Get ();
  GlobalValue::GetValueByName ("ppoMaxDynTttValue", uintegerValue);
  uint32_t ppoMaxDynTttOverride = uintegerValue.Get ();
  GlobalValue::GetValueByName ("bufferSize", uintegerValue);
  uint32_t bufferSize = uintegerValue.Get ();
  GlobalValue::GetValueByName ("enableTraces", booleanValue);
  bool enableTraces = booleanValue.Get ();
  GlobalValue::GetValueByName ("ppoSafetyBoost", booleanValue);
  bool ppoSafetyBoost = booleanValue.Get ();
  GlobalValue::GetValueByName ("e2lteEnabled", booleanValue);
  bool e2lteEnabled = booleanValue.Get ();
  GlobalValue::GetValueByName ("e2nrEnabled", booleanValue);
  bool e2nrEnabled = booleanValue.Get ();
  GlobalValue::GetValueByName ("outageThreshold", doubleValue);
  double outageThreshold = doubleValue.Get ();
  GlobalValue::GetValueByName ("handoverMode", stringValue);
  std::string handoverMode = stringValue.Get ();
  GlobalValue::GetValueByName ("scenarioMode", stringValue);
  std::string scenarioMode = stringValue.Get ();
  GlobalValue::GetValueByName ("e2TermIp", stringValue);
  std::string e2TermIp = stringValue.Get ();
  GlobalValue::GetValueByName ("enableE2FileLogging", booleanValue);
  bool enableE2FileLogging = booleanValue.Get ();
  GlobalValue::GetValueByName ("numberOfRaPreambles", uintegerValue);
  uint8_t numberOfRaPreambles = uintegerValue.Get ();
  GlobalValue::GetValueByName ("seed", uintegerValue);
  uint32_t simSeed = uintegerValue.Get ();

  (void) bufferSize;
  (void) enableE2FileLogging;
  (void) numberOfRaPreambles;

  GlobalValue::GetValueByName ("numBs", uintegerValue);
  uint32_t nMmWaveEnbNodes = uintegerValue.Get ();
  GlobalValue::GetValueByName ("numUe", uintegerValue);
  uint32_t nUeNodes = uintegerValue.Get ();
  GlobalValue::GetValueByName ("isd", doubleValue);
  double isd = doubleValue.Get ();
  GlobalValue::GetValueByName ("ueDiscRadius", doubleValue);
  double ueDiscRadius = doubleValue.Get ();
  GlobalValue::GetValueByName ("ueSpeedMin", doubleValue);
  double ueSpeedMin = doubleValue.Get ();
  GlobalValue::GetValueByName ("ueSpeedMax", doubleValue);
  double ueSpeedMax = doubleValue.Get ();
  GlobalValue::GetValueByName ("udpIntervalUs", uintegerValue);
  uint32_t udpIntervalUs = uintegerValue.Get ();
  GlobalValue::GetValueByName ("bandwidthHz", doubleValue);
  double bandwidth = doubleValue.Get ();
  GlobalValue::GetValueByName ("centerFrequencyHz", doubleValue);
  double centerFrequency = doubleValue.Get ();
  GlobalValue::GetValueByName ("mobilityPattern", stringValue);
  std::string mobilityPattern = stringValue.Get ();
  GlobalValue::GetValueByName ("metricSource", stringValue);
  std::string metricSource = stringValue.Get ();
  GlobalValue::GetValueByName ("outputDir", stringValue);
  std::string outputDir = stringValue.Get ();

  if (scenarioMode == "baseline")
    {
      handoverMode = "FixedTtt";
    }
  else if (scenarioMode == "cmf_heuristic")
    {
      handoverMode = "FixedTtt";
    }
  else if (scenarioMode == "ppo")
    {
      handoverMode = "DynamicTtt";
    }
  else if (scenarioMode == "online_ppo")
    {
      handoverMode = "NoAuto";
    }
  else if (scenarioMode.empty ())
    {
      scenarioMode = handoverMode;
    }

  double effectiveHoSinrDifference = hoSinrDifference;
  uint32_t fixedTttValue = 110;
  uint32_t minDynTttValue = 25;
  uint32_t maxDynTttValue = 150;
  if (scenarioMode == "baseline")
    {
      effectiveHoSinrDifference = baselineHoSinrDifference >= 0.0 ? baselineHoSinrDifference : 3.0;
      fixedTttValue = baselineFixedTttOverride > 0 ? baselineFixedTttOverride : 110;
    }
  else if (scenarioMode == "cmf_heuristic")
    {
      effectiveHoSinrDifference = cmfHoSinrDifference >= 0.0 ? cmfHoSinrDifference : 4.0;
      fixedTttValue = cmfFixedTttOverride > 0 ? cmfFixedTttOverride : 150;
    }
  else if (scenarioMode == "ppo")
    {
      effectiveHoSinrDifference = ppoInitialHoSinrDifference >= 0.0 ? ppoInitialHoSinrDifference : 3.0;
      minDynTttValue = ppoMinDynTttOverride > 0 ? ppoMinDynTttOverride : 25;
      maxDynTttValue = ppoMaxDynTttOverride > 0 ? ppoMaxDynTttOverride : 150;
    }
  else if (scenarioMode == "online_ppo")
    {
      effectiveHoSinrDifference = ppoInitialHoSinrDifference >= 0.0 ? ppoInitialHoSinrDifference : 6.0;
      minDynTttValue = ppoMinDynTttOverride > 0 ? ppoMinDynTttOverride : 150;
      maxDynTttValue = ppoMaxDynTttOverride > 0 ? ppoMaxDynTttOverride : 150;
    }

  RngSeedManager::SetSeed (1);
  RngSeedManager::SetRun (simSeed);
  g_metricSourceRuntime = metricSource;
  g_scenarioModeRuntime = scenarioMode;
  g_outageThresholdRuntime = outageThreshold;
  g_currentHoSinrDifference = effectiveHoSinrDifference;
  g_currentFixedTttValue = fixedTttValue;
  g_currentMinDynTttValue = minDynTttValue;
  g_currentMaxDynTttValue = maxDynTttValue;
  g_ppoSafetyBoostRuntime = ppoSafetyBoost;

  NS_LOG_UNCOND ("=========================================");
  NS_LOG_UNCOND ("  O-RAN Hexagonal Scenario - REAL");
  NS_LOG_UNCOND ("  Scenario: " << scenarioMode << " | HO Mode: " << handoverMode
                               << " | Seed: " << simSeed
                               << " | Metric source: " << metricSource);
  NS_LOG_UNCOND ("  HO SINR diff: " << effectiveHoSinrDifference
                                    << " dB | Fixed TTT: " << fixedTttValue
                                    << " ms | Dynamic TTT: " << minDynTttValue
                                    << "-" << maxDynTttValue << " ms");
  NS_LOG_UNCOND ("  BS: " << nMmWaveEnbNodes << " | UEs: " << nUeNodes);
  NS_LOG_UNCOND ("=========================================");

  uint8_t nLteEnbNodes = 1;

  Config::SetDefault ("ns3::LteEnbRrc::OutageThreshold", DoubleValue (outageThreshold));
  Config::SetDefault ("ns3::LteEnbRrc::SecondaryCellHandoverMode", StringValue (handoverMode));
  Config::SetDefault ("ns3::LteEnbRrc::HoSinrDifference", DoubleValue (effectiveHoSinrDifference));
  Config::SetDefault ("ns3::LteEnbRrc::FixedTttValue", UintegerValue (fixedTttValue));
  Config::SetDefault ("ns3::LteEnbRrc::MinDynTttValue", UintegerValue (minDynTttValue));
  Config::SetDefault ("ns3::LteEnbRrc::MaxDynTttValue", UintegerValue (maxDynTttValue));

  int numAntennasMcUe = 1;
  int numAntennasMmWave = 1;

  Config::SetDefault ("ns3::McUeNetDevice::AntennaNum", UintegerValue (numAntennasMcUe));
  Config::SetDefault ("ns3::MmWaveNetDevice::AntennaNum", UintegerValue (numAntennasMmWave));
  Config::SetDefault ("ns3::MmWavePhyMacCommon::Bandwidth", DoubleValue (bandwidth));
  Config::SetDefault ("ns3::MmWavePhyMacCommon::CenterFreq", DoubleValue (centerFrequency));
  Config::SetDefault ("ns3::MmWaveHelper::HarqEnabled", BooleanValue (false));
  Config::SetDefault ("ns3::MmWaveFlexTtiMacScheduler::HarqEnabled", BooleanValue (false));

  Ptr<MmWaveHelper> mmwaveHelper = CreateObject<MmWaveHelper> ();
  mmwaveHelper->SetHarqEnabled (false);
  mmwaveHelper->SetAttribute ("E2ModeLte", BooleanValue (e2lteEnabled));
  mmwaveHelper->SetAttribute ("E2ModeNr", BooleanValue (e2nrEnabled));
  mmwaveHelper->SetAttribute ("E2TermIp", StringValue (e2TermIp));
  mmwaveHelper->SetPathlossModelType ("ns3::ThreeGppUmiStreetCanyonPropagationLossModel");
  mmwaveHelper->SetChannelConditionModelType ("ns3::ThreeGppUmiStreetCanyonChannelConditionModel");

  Ptr<MmWavePointToPointEpcHelper> epcHelper = CreateObject<MmWavePointToPointEpcHelper> ();
  mmwaveHelper->SetEpcHelper (epcHelper);

  Ptr<Node> pgw = epcHelper->GetPgwNode ();
  NodeContainer remoteHostContainer;
  remoteHostContainer.Create (1);
  Ptr<Node> remoteHost = remoteHostContainer.Get (0);
  InternetStackHelper internet;
  internet.Install (remoteHostContainer);

  PointToPointHelper p2ph;
  p2ph.SetDeviceAttribute ("DataRate", DataRateValue (DataRate ("100Gb/s")));
  p2ph.SetDeviceAttribute ("Mtu", UintegerValue (2500));
  p2ph.SetChannelAttribute ("Delay", TimeValue (Seconds (0.010)));
  NetDeviceContainer internetDevices = p2ph.Install (pgw, remoteHost);
  Ipv4AddressHelper ipv4h;
  ipv4h.SetBase ("1.0.0.0", "255.0.0.0");
  Ipv4InterfaceContainer internetIpIfaces = ipv4h.Assign (internetDevices);
  Ipv4Address remoteHostAddr = internetIpIfaces.GetAddress (1);
  Ipv4StaticRoutingHelper ipv4RoutingHelper;
  Ptr<Ipv4StaticRouting> remoteHostStaticRouting =
      ipv4RoutingHelper.GetStaticRouting (remoteHost->GetObject<Ipv4> ());
  remoteHostStaticRouting->AddNetworkRouteTo (Ipv4Address ("7.0.0.0"), Ipv4Mask ("255.0.0.0"), 1);

  NodeContainer ueNodes;
  NodeContainer mmWaveEnbNodes;
  NodeContainer lteEnbNodes;
  NodeContainer allEnbNodes;
  mmWaveEnbNodes.Create (nMmWaveEnbNodes);
  lteEnbNodes.Create (nLteEnbNodes);
  ueNodes.Create (nUeNodes);
  allEnbNodes.Add (lteEnbNodes);
  allEnbNodes.Add (mmWaveEnbNodes);

  // Hexagonal positioning
  Vector centerPosition = Vector (maxXAxis / 2, maxYAxis / 2, 3);

  Ptr<ListPositionAllocator> enbPositionAlloc = CreateObject<ListPositionAllocator> ();

  // Central BS (LTE + mmWave co-located)
  enbPositionAlloc->Add (centerPosition);
  enbPositionAlloc->Add (centerPosition);

  // Hexagonal ring of mmWave BSs
  if (nMmWaveEnbNodes > 1)
    {
      uint32_t nRing = nMmWaveEnbNodes - 1;
      for (uint32_t i = 0; i < nRing; ++i)
        {
          double angle = (2.0 * M_PI * i) / nRing;
          double x = centerPosition.x + isd * cos (angle);
          double y = centerPosition.y + isd * sin (angle);
          enbPositionAlloc->Add (Vector (x, y, 3));
        }
    }

  MobilityHelper enbmobility;
  enbmobility.SetMobilityModel ("ns3::ConstantPositionMobilityModel");
  enbmobility.SetPositionAllocator (enbPositionAlloc);
  enbmobility.Install (allEnbNodes);

  MobilityHelper uemobility;
  if (mobilityPattern == "line")
    {
      Ptr<ListPositionAllocator> uePositionAlloc = CreateObject<ListPositionAllocator> ();
      for (uint32_t u = 0; u < nUeNodes; ++u)
        {
          const double yOffset = (static_cast<int32_t> (u) - static_cast<int32_t> (nUeNodes / 2)) * 30.0;
          uePositionAlloc->Add (Vector (centerPosition.x - (isd * 2.5), centerPosition.y + yOffset, 1.5));
        }

      uemobility.SetMobilityModel ("ns3::ConstantVelocityMobilityModel");
      uemobility.SetPositionAllocator (uePositionAlloc);
      uemobility.Install (ueNodes);

      const double lineSpeed = std::max (ueSpeedMin, ueSpeedMax);
      for (uint32_t u = 0; u < ueNodes.GetN (); ++u)
        {
          ueNodes.Get (u)->GetObject<ConstantVelocityMobilityModel> ()->SetVelocity (Vector (lineSpeed, 0.0, 0.0));
        }
    }
  else
    {
      Ptr<UniformDiscPositionAllocator> uePositionAlloc = CreateObject<UniformDiscPositionAllocator> ();
      uePositionAlloc->SetX (centerPosition.x);
      uePositionAlloc->SetY (centerPosition.y);
      uePositionAlloc->SetRho (ueDiscRadius);

      Ptr<UniformRandomVariable> speed = CreateObject<UniformRandomVariable> ();
      speed->SetAttribute ("Min", DoubleValue (ueSpeedMin));
      speed->SetAttribute ("Max", DoubleValue (ueSpeedMax));

      uemobility.SetMobilityModel ("ns3::RandomWalk2dOutdoorMobilityModel", "Speed",
                                   PointerValue (speed), "Bounds",
                                   RectangleValue (Rectangle (0, maxXAxis, 0, maxYAxis)));
      uemobility.SetPositionAllocator (uePositionAlloc);
      uemobility.Install (ueNodes);
    }

  NetDeviceContainer lteEnbDevs = mmwaveHelper->InstallLteEnbDevice (lteEnbNodes);
  NetDeviceContainer mmWaveEnbDevs = mmwaveHelper->InstallEnbDevice (mmWaveEnbNodes);
  NetDeviceContainer mcUeDevs = mmwaveHelper->InstallMcUeDevice (ueNodes);

  internet.Install (ueNodes);
  Ipv4InterfaceContainer ueIpIface;
  ueIpIface = epcHelper->AssignUeIpv4Address (NetDeviceContainer (mcUeDevs));

  for (uint32_t u = 0; u < ueNodes.GetN (); ++u)
    {
      Ptr<Node> ueNode = ueNodes.Get (u);
      Ptr<Ipv4StaticRouting> ueStaticRouting =
          ipv4RoutingHelper.GetStaticRouting (ueNode->GetObject<Ipv4> ());
      ueStaticRouting->SetDefaultRoute (epcHelper->GetUeDefaultGatewayAddress (), 1);
    }

  mmwaveHelper->AddX2Interface (lteEnbNodes, mmWaveEnbNodes);
  mmwaveHelper->AttachToClosestEnb (mcUeDevs, mmWaveEnbDevs, lteEnbDevs);

  uint16_t portUdp = 60000;
  Address sinkLocalAddressUdp (InetSocketAddress (Ipv4Address::GetAny (), portUdp));
  PacketSinkHelper sinkHelperUdp ("ns3::UdpSocketFactory", sinkLocalAddressUdp);
  AddressValue serverAddressUdp (InetSocketAddress (remoteHostAddr, portUdp));

  ApplicationContainer sinkApp;
  sinkApp.Add (sinkHelperUdp.Install (remoteHost));

  ApplicationContainer clientApp;

  for (uint32_t u = 0; u < ueNodes.GetN (); ++u)
    {
      PacketSinkHelper dlPacketSinkHelper ("ns3::UdpSocketFactory",
                                           InetSocketAddress (Ipv4Address::GetAny (), 1234));
      sinkApp.Add (dlPacketSinkHelper.Install (ueNodes.Get (u)));
      UdpClientHelper dlClient (ueIpIface.GetAddress (u), 1234);
      dlClient.SetAttribute ("Interval", TimeValue (MicroSeconds (udpIntervalUs)));
      dlClient.SetAttribute ("MaxPackets", UintegerValue (UINT32_MAX));
      dlClient.SetAttribute ("PacketSize", UintegerValue (1280));
      clientApp.Add (dlClient.Install (remoteHost));
    }

  GlobalValue::GetValueByName ("simTime", doubleValue);
  double simTime = doubleValue.Get ();
  sinkApp.Start (Seconds (0));
  clientApp.Start (MilliSeconds (100));
  clientApp.Stop (Seconds (simTime - 0.1));

  if (enableTraces)
    {
      mmwaveHelper->EnableTraces ();
    }

  Ptr<LteHelper> lteHelper = CreateObject<LteHelper> ();
  lteHelper->Initialize ();
  lteHelper->EnablePhyTraces ();
  lteHelper->EnableMacTraces ();

  PrintGnuplottableUeListToFile ("ues.txt");
  PrintGnuplottableEnbListToFile ("enbs.txt");

  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteUeRrc/ConnectionEstablished",
                           MakeCallback (&NotifyConnectionEstablishedUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteUeRrc/HandoverStart",
                           MakeCallback (&NotifyHandoverStartUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/MmWaveUeRrc/HandoverStart",
                           MakeCallback (&NotifyHandoverStartUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteUeRrc/HandoverEndOk",
                           MakeCallback (&NotifyHandoverEndOkUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/MmWaveUeRrc/HandoverEndOk",
                           MakeCallback (&NotifyHandoverEndOkUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteUeRrc/HandoverEndError",
                           MakeCallback (&NotifyHandoverEndErrorUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/MmWaveUeRrc/HandoverEndError",
                           MakeCallback (&NotifyHandoverEndErrorUe));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteEnbRrc/HandoverStart",
                           MakeCallback (&NotifyHandoverStartEnb));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteEnbRrc/HandoverEndOk",
                           MakeCallback (&NotifyHandoverEndOkEnb));
  Config::ConnectFailSafe ("/NodeList/*/DeviceList/*/LteEnbRrc/NotifyMmWaveSinr",
                           MakeCallback (&NotifyMmWaveSinr));

  FlowMonitorHelper flowmon;
  Ptr<FlowMonitor> monitor = flowmon.InstallAll ();
  if (scenarioMode == "ppo" || scenarioMode == "online_ppo")
    {
      Simulator::Schedule (Seconds (0.5), &ApplyPpoHandoverControl, monitor, nUeNodes);
    }

  NS_LOG_UNCOND ("Simulation time is " << simTime << " seconds ");
  Simulator::Stop (Seconds (simTime));
  NS_LOG_INFO ("Run Simulation.");
  Simulator::Run ();

  if (!outputDir.empty () && outputDir.back () == '/')
    {
      outputDir.pop_back ();
    }
  std::string outputFilename =
      outputDir + "/real_ns3_" + scenarioMode + "_seed" + std::to_string (simSeed) + ".csv";
  WriteMetricsCsv (outputFilename, simTime, nUeNodes, scenarioMode, simSeed, monitor, bandwidth);

  NS_LOG_INFO (lteHelper);
  Simulator::Destroy ();
  NS_LOG_INFO ("Done.");
  return 0;
}
