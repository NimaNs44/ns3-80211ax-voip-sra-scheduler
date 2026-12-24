
#include "ns3/applications-module.h"
#include "ns3/core-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/internet-module.h"
#include "ns3/mobility-module.h"
#include "ns3/network-module.h"
#include "ns3/wifi-module.h"

#include <cmath>
#include <fstream>
#include <vector>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("VoipAxScenario");


static constexpr uint8_t kVoIpTos = 0xc0;

struct CodecParams
{
    uint32_t payloadBytes;
    Time packetInterval;
};

static CodecParams
GetCodecParams(const std::string& codec)
{
    if (codec == "g711")
    {
        return {160, MilliSeconds(20)};
    }
    else if (codec == "g729")
    {
        return {20, MilliSeconds(20)};
    }
    NS_FATAL_ERROR("Codec ناشناخته: " << codec << " (فقط g711 یا g729)");
}

// -----------------------------------------------------------------------

// -----------------------------------------------------------------------
static bool
CacAdmit(uint32_t currentActiveUsers,
         double alpha,
         Time tCycle,
         uint32_t maxUsersPerMuFrame,
         Time worstCaseFrameDuration)
{
    uint32_t candidateUsers = currentActiveUsers + 1; // شامل کاربر جدید
    uint32_t nFrames =
        static_cast<uint32_t>(std::ceil(static_cast<double>(candidateUsers) / maxUsersPerMuFrame));

    Time tVoEstimate = Time(nFrames * worstCaseFrameDuration.GetTimeStep());
    bool admit = (tVoEstimate.GetSeconds() / tCycle.GetSeconds()) <= alpha;

    NS_LOG_INFO("CAC: candidateUsers=" << candidateUsers << " nFrames=" << nFrames
                                       << " T_VO_est=" << tVoEstimate.As(Time::MS)
                                       << " threshold=" << (alpha * tCycle.GetSeconds() * 1000)
                                       << "ms -> " << (admit ? "ACCEPT" : "REJECT"));
    return admit;
}

int
main(int argc, char* argv[])
{
    uint32_t nVoip = 10;
    std::string codec = "g711";
    std::string schedulerType = "sra"; // "sra" | "rr" | "su"
    double alpha = 0.75;
    Time simTime = Seconds(10.0);
    bool enableCac = true;

    CommandLine cmd;
    cmd.AddValue("nVoip", "تعداد ایستگاه‌های VoIP (قبل از اعمال CAC)", nVoip);
    cmd.AddValue("codec", "g711 یا g729", codec);
    cmd.AddValue("scheduler", "sra | rr | su", schedulerType);
    cmd.AddValue("alpha", "ضریب CAC (پیش‌فرض مقاله: 0.75)", alpha);
    cmd.AddValue("enableCac", "فعال/غیرفعال کردن CAC", enableCac);
    cmd.Parse(argc, argv);

    CodecParams cp = GetCodecParams(codec);
    Time tCycle = cp.packetInterval; // طبق Appendix B: T_cycle = min(P_time) با کدک همگن

    // -----------------------------------------------------------------
   
    Time worstCaseFrameDuration = MicroSeconds(300);

    // -----------------------------------------------------------------
    // گره‌ها
    // -----------------------------------------------------------------
    NodeContainer apNode;
    apNode.Create(1);
    NodeContainer voipStas;
    voipStas.Create(nVoip);
    NodeContainer beSta;
    beSta.Create(1);

    // -----------------------------------------------------------------
    // کانال و PHY
    // -----------------------------------------------------------------
    YansWifiChannelHelper channel = YansWifiChannelHelper::Default();
    YansWifiPhyHelper phy;
    phy.SetChannel(channel.Create());

    WifiHelper wifi;
    wifi.SetStandard(WIFI_STANDARD_80211ax);

  
    const std::string kFixedMcs = "HeMcs7";

    WifiMacHelper mac;
    Ssid ssid = Ssid("voip-ax");

    // --- AP ---
    mac.SetType("ns3::ApWifiMac", "Ssid", SsidValue(ssid));

    if (schedulerType == "sra")
    {
        mac.SetMultiUserScheduler("ns3::SraMultiUserScheduler", "NStations", UintegerValue(9));
    }
    else if (schedulerType == "rr")
    {
        mac.SetMultiUserScheduler("ns3::RrMultiUserScheduler",
                                  "NStations",
                                  UintegerValue(9),
                                  "EnableUlOfdma",
                                  BooleanValue(false),
                                  "EnableBsrp",
                                  BooleanValue(false));
    }
    else if (schedulerType != "su")
    {
        NS_FATAL_ERROR("scheduler باید یکی از sra|rr|su باشد");
    }
    // schedulerType == "su": هیچ MultiUserScheduler نصب نمی‌کنیم -- ns-3 به‌طور
    // پیش‌فرض تک‌کاربره (SU) کار می‌کند.

    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager",
                                 "DataMode",
                                 StringValue(kFixedMcs),
                                 "ControlMode",
                                 StringValue(kFixedMcs));
    NetDeviceContainer apDevice = wifi.Install(phy, mac, apNode);

    // --- STAها ---
    mac.SetType("ns3::StaWifiMac", "Ssid", SsidValue(ssid));

    NetDeviceContainer staDevices;
    for (uint32_t i = 0; i < nVoip; ++i)
    {
        wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager",
                                     "DataMode",
                                     StringValue(kFixedMcs),
                                     "ControlMode",
                                     StringValue(kFixedMcs));
        staDevices.Add(wifi.Install(phy, mac, voipStas.Get(i)));
    }
    // ایستگاه BE هم همان MCS ثابت را می‌گیرد (طبق ساده‌سازی بالا)
    wifi.SetRemoteStationManager("ns3::ConstantRateWifiManager",
                                 "DataMode",
                                 StringValue(kFixedMcs),
                                 "ControlMode",
                                 StringValue(kFixedMcs));
    staDevices.Add(wifi.Install(phy, mac, beSta));

    // -----------------------------------------------------------------
    // Mobility (ثابت -- فقط برای این‌که RSSI/propagation معنی داشته باشد)
    // -----------------------------------------------------------------
    MobilityHelper mobility;
    mobility.SetPositionAllocator("ns3::RandomDiscPositionAllocator",
                                  "X",
                                  DoubleValue(0.0),
                                  "Y",
                                  DoubleValue(0.0),
                                  "Rho",
                                  StringValue("ns3::UniformRandomVariable[Min=0|Max=10]"));
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    mobility.Install(voipStas);
    mobility.Install(beSta);
    mobility.Install(apNode);

    // -----------------------------------------------------------------
    // پشته IP
    // -----------------------------------------------------------------
    InternetStackHelper stack;
    stack.Install(apNode);
    stack.Install(voipStas);
    stack.Install(beSta);

    Ipv4AddressHelper address;
    address.SetBase("10.1.1.0", "255.255.255.0");
    Ipv4InterfaceContainer apIf = address.Assign(apDevice);
    Ipv4InterfaceContainer staIfs = address.Assign(staDevices);
    // staIfs[0..nVoip-1] = ایستگاه‌های VoIP ; staIfs[nVoip] = ایستگاه BE

    // -----------------------------------------------------------------
    // ترافیک VoIP: برای هر ایستگاه، اگر CAC قبول کرد، دو OnOffApplication
    // نصب می‌کنیم (STA->AP و AP->STA)، با نرخ متناظر با کدک انتخابی و ToS
    // متناظر با AC_VO.
    // -----------------------------------------------------------------
    uint16_t voipPortBase = 5000;
    ApplicationContainer voipSenders, voipSinks;
    uint32_t admittedUsers = 0;

    uint32_t rtpUdpIpHeaderBytes = 40; // تخمین سربار RTP+UDP+IP (~12+8+20)
    uint32_t packetSize = cp.payloadBytes + rtpUdpIpHeaderBytes;
    DataRate voipRate(static_cast<uint64_t>(packetSize) * 8 / cp.packetInterval.GetSeconds());

    for (uint32_t i = 0; i < nVoip; ++i)
    {
        bool admitted = true;
        if (enableCac)
        {
            admitted = CacAdmit(admittedUsers, alpha, tCycle, 9, worstCaseFrameDuration);
        }
        if (!admitted)
        {
            NS_LOG_INFO("CAC: rejecting station " << i);
            continue;
        }
        admittedUsers++;

        uint16_t portUl = voipPortBase + 2 * i;
        uint16_t portDl = voipPortBase + 2 * i + 1;

        // --- STA -> AP (uplink) ---
        {
            InetSocketAddress remote(apIf.GetAddress(0), portUl);
            remote.SetTos(kVoIpTos); // *** این خط واقعاً AC را تعیین می‌کند (تاییدشده) ***
            OnOffHelper onoff("ns3::UdpSocketFactory", remote);
            onoff.SetAttribute("DataRate", DataRateValue(voipRate));
            onoff.SetAttribute("PacketSize", UintegerValue(packetSize));
            onoff.SetAttribute("OnTime", StringValue("ns3::ConstantRandomVariable[Constant=1]"));
            onoff.SetAttribute("OffTime", StringValue("ns3::ConstantRandomVariable[Constant=0]"));
            ApplicationContainer app = onoff.Install(voipStas.Get(i));
            app.Start(Seconds(1.0));
            app.Stop(simTime);
            voipSenders.Add(app);

            PacketSinkHelper sink("ns3::UdpSocketFactory",
                                  InetSocketAddress(Ipv4Address::GetAny(), portUl));
            ApplicationContainer sinkApp = sink.Install(apNode.Get(0));
            sinkApp.Start(Seconds(0.5));
            sinkApp.Stop(simTime + Seconds(1.0));
            voipSinks.Add(sinkApp);
        }

        // --- AP -> STA (downlink) ---
        {
            InetSocketAddress remote(staIfs.GetAddress(i), portDl);
            remote.SetTos(kVoIpTos); // *** این خط واقعاً AC را تعیین می‌کند (تاییدشده) ***
            OnOffHelper onoff("ns3::UdpSocketFactory", remote);
            onoff.SetAttribute("DataRate", DataRateValue(voipRate));
            onoff.SetAttribute("PacketSize", UintegerValue(packetSize));
            onoff.SetAttribute("OnTime", StringValue("ns3::ConstantRandomVariable[Constant=1]"));
            onoff.SetAttribute("OffTime", StringValue("ns3::ConstantRandomVariable[Constant=0]"));
            ApplicationContainer app = onoff.Install(apNode.Get(0));
            app.Start(Seconds(1.0));
            app.Stop(simTime);
            voipSenders.Add(app);

            PacketSinkHelper sink("ns3::UdpSocketFactory",
                                  InetSocketAddress(Ipv4Address::GetAny(), portDl));
            ApplicationContainer sinkApp = sink.Install(voipStas.Get(i));
            sinkApp.Start(Seconds(0.5));
            sinkApp.Stop(simTime + Seconds(1.0));
            voipSinks.Add(sinkApp);
        }
    }

    NS_LOG_UNCOND("CAC: " << admittedUsers << " از " << nVoip << " ایستگاه VoIP قبول شدند"
                          << " (scheduler=" << schedulerType << ", codec=" << codec << ")");

    // -----------------------------------------------------------------
    // ترافیک BE: یک ایستگاه با دانلود پیوسته 1000 بایتی (بخش 4.1 مقاله)
    // -----------------------------------------------------------------
    uint16_t bePort = 6000;
    {
        OnOffHelper onoff("ns3::UdpSocketFactory",
                          InetSocketAddress(staIfs.GetAddress(nVoip), bePort));
        onoff.SetAttribute("DataRate", DataRateValue(DataRate("100Mbps"))); // اشباع‌کننده
        onoff.SetAttribute("PacketSize", UintegerValue(1000));
        onoff.SetAttribute("OnTime", StringValue("ns3::ConstantRandomVariable[Constant=1]"));
        onoff.SetAttribute("OffTime", StringValue("ns3::ConstantRandomVariable[Constant=0]"));
        ApplicationContainer app = onoff.Install(apNode.Get(0));
        app.Start(Seconds(1.0));
        app.Stop(simTime);

        PacketSinkHelper sink("ns3::UdpSocketFactory",
                              InetSocketAddress(Ipv4Address::GetAny(), bePort));
        ApplicationContainer sinkApp = sink.Install(beSta.Get(0));
        sinkApp.Start(Seconds(0.5));
        sinkApp.Stop(simTime + Seconds(1.0));
    }

    // -----------------------------------------------------------------
    // FlowMonitor
    // -----------------------------------------------------------------
    FlowMonitorHelper flowmonHelper;
    Ptr<FlowMonitor> monitor = flowmonHelper.InstallAll();

    Simulator::Stop(simTime + Seconds(2.0));
    Simulator::Run();

    monitor->CheckForLostPackets();
    Ptr<Ipv4FlowClassifier> classifier =
        DynamicCast<Ipv4FlowClassifier>(flowmonHelper.GetClassifier());
    FlowMonitor::FlowStatsContainer stats = monitor->GetFlowStats();

    double beThroughputKbps = 0.0;
    double sumVoipDelayMs = 0.0;
    uint64_t voipFlowCount = 0;

    for (auto const& kv : stats)
    {
        Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow(kv.first);
        bool isVoip = (t.destinationPort >= voipPortBase && t.destinationPort < bePort);
        bool isBe = (t.destinationPort == bePort);

        if (isVoip && kv.second.rxPackets > 0)
        {
            double avgDelayMs =
                (kv.second.delaySum.GetSeconds() / kv.second.rxPackets) * 1000.0;
            sumVoipDelayMs += avgDelayMs;
            voipFlowCount++;
        }
        else if (isBe)
        {
            double duration = (kv.second.timeLastRxPacket - kv.second.timeFirstTxPacket).GetSeconds();
            if (duration > 0)
            {
                beThroughputKbps = (kv.second.rxBytes * 8.0 / duration) / 1000.0;
            }
        }
    }

    double avgVoipDelayMs = (voipFlowCount > 0) ? (sumVoipDelayMs / voipFlowCount) : 0.0;

    // خروجی خلاصه -- برای جمع‌آوری در اسکریپت مقایسه (CSV)
    std::cout << "RESULT,scheduler=" << schedulerType << ",codec=" << codec
              << ",nVoip=" << nVoip << ",admitted=" << admittedUsers
              << ",avgVoipDelayMs=" << avgVoipDelayMs << ",beThroughputKbps=" << beThroughputKbps
              << std::endl;

    Simulator::Destroy();
    return 0;
}