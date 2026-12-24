
#include "sra-multi-user-scheduler.h"

#include "ns3/he-configuration.h"
#include "ns3/he-frame-exchange-manager.h"
#include "ns3/he-phy.h"

#include "ns3/assert.h"
#include "ns3/log.h"
#include "ns3/wifi-mac-queue.h"
#include "ns3/wifi-psdu.h"

#include <algorithm>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("SraMultiUserScheduler");
NS_OBJECT_ENSURE_REGISTERED(SraMultiUserScheduler);

TypeId
SraMultiUserScheduler::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::SraMultiUserScheduler")
            .SetParent<MultiUserScheduler>()
            .SetGroupName("Wifi")
            .AddConstructor<SraMultiUserScheduler>()
            .AddAttribute("NStations",
                          "Max number of stations multiplexed in one DL MU frame "
                          "(paper default: 9, with central-26-tone RU enabled)",
                          UintegerValue(9),
                          MakeUintegerAccessor(&SraMultiUserScheduler::m_nStations),
                          MakeUintegerChecker<uint8_t>(1, 9));
    return tid;
}

SraMultiUserScheduler::SraMultiUserScheduler()
{
    NS_LOG_FUNCTION(this);
}

SraMultiUserScheduler::~SraMultiUserScheduler()
{
    NS_LOG_FUNCTION_NOARGS();
}

void
SraMultiUserScheduler::DoInitialize()
{
    NS_LOG_FUNCTION(this);
    NS_ASSERT(m_apMac);
    m_apMac->TraceConnectWithoutContext(
        "AssociatedSta",
        MakeCallback(&SraMultiUserScheduler::NotifyStationAssociated, this));
    m_apMac->TraceConnectWithoutContext(
        "DeAssociatedSta",
        MakeCallback(&SraMultiUserScheduler::NotifyStationDeassociated, this));
    MultiUserScheduler::DoInitialize();
}

void
SraMultiUserScheduler::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_staListVo.clear();
    m_candidates.clear();
    m_txParams.Clear();
    m_apMac->TraceDisconnectWithoutContext(
        "AssociatedSta",
        MakeCallback(&SraMultiUserScheduler::NotifyStationAssociated, this));
    m_apMac->TraceDisconnectWithoutContext(
        "DeAssociatedSta",
        MakeCallback(&SraMultiUserScheduler::NotifyStationDeassociated, this));
    MultiUserScheduler::DoDispose();
}

void
SraMultiUserScheduler::NotifyStationAssociated(uint16_t aid, Mac48Address address)
{
    NS_LOG_FUNCTION(this << aid << address);
    if (!m_apMac->GetHeSupported(address))
    {
        return;
    }
    m_staListVo.push_back(MasterInfo{aid, address});
}

void
SraMultiUserScheduler::NotifyStationDeassociated(uint16_t aid, Mac48Address address)
{
    NS_LOG_FUNCTION(this << aid << address);
    (void)address; // فقط برای رفع هشدار unused-parameter -- NS_UNUSED بدون core-module.h در دسترس نیست
    m_staListVo.remove_if([&aid](const MasterInfo& info) { return info.aid == aid; });
}

MultiUserScheduler::TxFormat
SraMultiUserScheduler::SelectTxFormat()
{
    NS_LOG_FUNCTION(this);
    // این نسخه فقط DL OFDMA را پیاده می‌کند (طبق فرض مقاله که UL همان
    // تخصیص DL را کپی می‌کند -- پیاده‌سازی واقعی UL یک قدم بعدی جداست).
    return TrySendingDlMuPpdu();
}

MultiUserScheduler::TxFormat
SraMultiUserScheduler::TrySendingDlMuPpdu()
{
    NS_LOG_FUNCTION(this);

    if (m_staListVo.empty())
    {
        NS_LOG_DEBUG("No HE stations associated: return SU_TX");
        return TxFormat::SU_TX;
    }

    Ptr<HeConfiguration> heConfiguration = m_apMac->GetHeConfiguration();
    NS_ASSERT(heConfiguration);

    m_txParams.Clear();
    m_txParams.m_txVector.SetPreambleType(WIFI_PREAMBLE_HE_MU);
    m_txParams.m_txVector.SetChannelWidth(m_allowedWidth);
    m_txParams.m_txVector.SetGuardInterval(heConfiguration->GetGuardInterval().GetNanoSeconds());
    m_txParams.m_txVector.SetBssColor(heConfiguration->GetBssColor());

    Time actualAvailableTime = (m_initialFrame ? Time::Min() : m_availableTime);
    WifiPhyBand band = m_apMac->GetWifiPhy(m_linkId)->GetPhyBand();

    // -----------------------------------------------------------------
    // مرحله ۱ (خط 1-5 Algorithm 1): برای هر ایستگاهی که MPDU در صف AC_VO
    // دارد، peek کن، MCS/Nss را بگیر و یک مدت تخمینی اولیه (با فرض یک
    // RU242 -- کل کانال، بهترین‌حالت) برای رتبه‌بندی نسبی حساب کن.
    //
    // نکته: AC_VO دو TID دارد (طبق 802.1D: TID 6 و 7)، نه یکی. بسته به
    // نگاشت ToS->priority ممکن است بسته‌های ما به هرکدام از این دو TID
    // برسند -- پس هر دو را چک می‌کنیم (نه فقط GetHighTid()).
    // -----------------------------------------------------------------
    std::vector<uint8_t> voTids = {wifiAcList.at(AC_VO).GetLowTid(),
                                   wifiAcList.at(AC_VO).GetHighTid()};
    std::vector<VoCandidateInfo> allCandidates;

    for (auto staIt = m_staListVo.begin(); staIt != m_staListVo.end(); ++staIt)
    {
        Ptr<WifiMpdu> mpdu;
        for (uint8_t tid : voTids)
        {
            if (!m_apMac->GetBaAgreementEstablishedAsOriginator(staIt->address, tid))
            {
                continue; // بدون توافق Block Ack، MU frame ممکن نیست
            }
            mpdu = m_apMac->GetQosTxop(AC_VO)->PeekNextMpdu(m_linkId, tid, staIt->address);
            if (mpdu)
            {
                break; // این ایستگاه روی این TID چیزی برای فرستادن دارد
            }
        }
        if (!mpdu)
        {
            continue; // چیزی در هیچ‌کدام از دو TID صف VO برای این ایستگاه نیست
        }
        mpdu = GetHeFem(m_linkId)->CreateAliasIfNeeded(mpdu);

        WifiTxVector suTxVector =
            GetWifiRemoteStationManager(m_linkId)->GetDataTxVector(mpdu->GetHeader(), m_allowedWidth);

        VoCandidateInfo info;
        info.staIt = staIt;
        info.mpdu = mpdu;
        info.mpduSize = mpdu->GetSize();
        info.mcs = suTxVector.GetMode().GetMcsValue();
        info.nss = suTxVector.GetNss();
        info.refDuration =
            WifiPhy::CalculateTxDuration(info.mpduSize, suTxVector, band, staIt->aid);
        allCandidates.push_back(info);
    }

    if (allCandidates.empty())
    {
        NS_LOG_DEBUG("No station has a pending VO MPDU: return SU_TX");
        return TxFormat::SU_TX;
    }

    // -----------------------------------------------------------------
    // مرحله ۲ (خط 6 Algorithm 1): مرتب‌سازی نزولی بر اساس مدت تخمینی
    // -----------------------------------------------------------------
    std::sort(allCandidates.begin(), allCandidates.end(),
              [](const VoCandidateInfo& a, const VoCandidateInfo& b) {
                  return a.refDuration > b.refDuration;
              });

    // -----------------------------------------------------------------
    // مرحله ۳ (خط 7-13 Algorithm 1، ساده‌شده برای یک فراخوانی از این تابع):
    // این فریم را با حداکثر m_nStations تای اول کاندیدهای مرتب‌شده پر کن.
    // (فراخوانی بعدی NotifyAccessGranted طبیعتاً فریم بعدی را با باقیمانده
    // صف می‌سازد -- بنابراین رفتار چندفریمی Algorithm 1 در طول زمان تکرار
    // شبیه‌سازی به‌طور طبیعی حاصل می‌شود، نه در یک فراخوانی.)
    // -----------------------------------------------------------------
    std::size_t count = std::min<std::size_t>(m_nStations, allCandidates.size());

    // -----------------------------------------------------------------
    // *** فیکس باگ رانتایم (he-phy.cc:447 NS_ASSERT در DoResetReceive) ***
    //
    // اگر فقط ۱ کاندید داریم، بهترین ردیف جدول همیشه ردیف ۱۲ (یک RU242
    // تنها -- یعنی کل کانال) خواهد بود. طبق مستندات طراحی خودِ ns-3.40
    // (wifi-design.rst): "the TXVECTOR determines it carries information
    // for MU-MIMO if all users are assigned the same RU, otherwise it
    // corresponds to an OFDMA transmission." با ۱ کاربر روی ۱ RU242،
    // PHY این PPDU را MU-MIMO تفسیر می‌کند (نه OFDMA) و وارد مسیر کدی
    // می‌شود که برای سناریوی ما (بدون MU-MIMO واقعی) طراحی نشده --
    // همین باعث ناهم‌خوانی بین duration محاسبه‌شده در TX و آنچه در
    // DoResetReceive هنگام دریافت چک می‌شود می‌گردد.
    //
    // راه‌حل: "Multi-User" با ۱ کاربر از نظر مفهومی هم بی‌معنی است --
    // فلسفه‌ی SRA وقتی صدق می‌کند که چند ایستگاه هم‌زمان در یک فریم
    // چیده شوند. پس با کمتر از ۲ کاندید، به SU_TX عادی برمی‌گردیم و
    // اجازه می‌دهیم AP با فریم تک‌کاربره‌ی معمولی (غیر MU) ارسال کند.
    // -----------------------------------------------------------------
    if (count < 2)
    {
        NS_LOG_DEBUG("Only " << count
                             << " VO candidate(s): not worth a MU frame, return SU_TX");
        return TxFormat::SU_TX;
    }

    std::vector<VoCandidateInfo> frameCandidates(allCandidates.begin(),
                                                 allCandidates.begin() + count);

    // -----------------------------------------------------------------
    // مرحله ۴ (Algorithm 2 -- get_allocation): بهترین ردیف جدول RU را پیدا کن
    // -----------------------------------------------------------------
    AllocationResult alloc = ChooseRuAllocation(frameCandidates);

    if (alloc.chosenRuAllocationByte < 0)
    {
        NS_LOG_DEBUG("No feasible RU allocation found: return SU_TX");
        return TxFormat::SU_TX;
    }

    NS_LOG_DEBUG("Chosen RU allocation byte=" << alloc.chosenRuAllocationByte
                                              << " unusedRu=" << alloc.unusedRu
                                              << " T_MU-SDU=" << alloc.tMuSdu.As(Time::US));

    // -----------------------------------------------------------------
    // مرحله ۵: HeMuUserInfo واقعی را با RU تخصیص‌یافته ست کن و با
    // TryAddMpdu محدودیت‌های زمانی/اندازه را بررسی کن (دقیقاً مثل RR)
    //
    // *** فیکس باگ رانتایم (he-phy.cc:447 NS_ASSERT در DoResetReceive) ***
    // اگر TryAddMpdu این کاندید را رد کند، قبلاً entry مربوطه‌اش را با
    // SetHeMuUserInfo از قبل روی m_txParams.m_txVector ثبت کرده بودیم و
    // هیچ‌وقت پاکش نمی‌کردیم -- یعنی یک "کاربر شبح" با RU رزروشده ولی
    // بدون PSDU واقعی در txVector می‌ماند. این باعث می‌شد duration/Length
    // که در L-SIG هنگام ساخت PPDU محاسبه می‌شود (بر اساس تعداد کاربرهای
    // txVector) با تعداد واقعی کاربرهایی که در ComputeDlMuInfo سرویس
    // می‌شوند (بر اساس m_candidates) ناهم‌خوان باشد -- دقیقاً همان
    // ناهم‌خوانی‌ای که در he-phy.cc:447 موقع دریافت تشخیص داده می‌شود.
    // فیکس: اگر TryAddMpdu رد کرد، entry تازه‌ثبت‌شده را از
    // HeMuUserInfoMap پاک کن تا txVector همیشه دقیقاً منعکس‌کننده‌ی
    // کاربرهایی باشد که واقعاً در این فریم سرویس می‌شوند.
    // -----------------------------------------------------------------
    m_candidates.clear();
    for (std::size_t i = 0; i < frameCandidates.size(); ++i)
    {
        auto& cand = frameCandidates[i];
        cand.assignedRu = alloc.assignedRus[i];

        m_txParams.m_txVector.SetHeMuUserInfo(cand.staIt->aid,
                                              {cand.assignedRu, cand.mcs, cand.nss});

        if (!GetHeFem(m_linkId)->TryAddMpdu(cand.mpdu, m_txParams, actualAvailableTime))
        {
            NS_LOG_DEBUG("Adding the peeked frame violates the time constraints for AID "
                        << cand.staIt->aid << " -- dropping it from this MU frame");
            m_txParams.m_txVector.GetHeMuUserInfoMap().erase(cand.staIt->aid);
            continue;
        }
        m_candidates.push_back(cand);
    }

    if (m_candidates.empty())
    {
        NS_LOG_DEBUG("No candidate survived TryAddMpdu: return SU_TX");
        return TxFormat::SU_TX;
    }

    if (m_candidates.size() < 2)
    {
        // بعد از حذف کاندیدهای رد‌شده توسط TryAddMpdu، ممکن است فقط ۱ کاربر
        // واقعی باقی مانده باشد -- همان دلیل قبلی (ابهام MU-MIMO با ۱ کاربر
        // روی ۱ RU) اینجا هم صدق می‌کند، پس به SU_TX برمی‌گردیم.
        NS_LOG_DEBUG("Only " << m_candidates.size()
                             << " candidate(s) survived TryAddMpdu: return SU_TX");
        return TxFormat::SU_TX;
    }

    return TxFormat::DL_MU_TX;
}

SraMultiUserScheduler::AllocationResult
SraMultiUserScheduler::ChooseRuAllocation(const std::vector<VoCandidateInfo>& sortedCandidates) const
{
    NS_LOG_FUNCTION(this << sortedCandidates.size());

    AllocationResult best;
    const std::size_t n = sortedCandidates.size();
    WifiPhyBand band = m_apMac->GetWifiPhy(m_linkId)->GetPhyBand();

    for (const auto& row : kRuAllocationTable)
    {
        if (row.totalRu < n)
        {
            continue; // این ترکیب جای کافی برای همه کاندیدها ندارد
        }

        std::vector<HeRu::RuSpec> ruSpecs = HeRu::GetRuSpecs(row.ruAllocationByte);
        NS_ASSERT_MSG(ruSpecs.size() == row.totalRu,
                      "kRuAllocationTable و HeRu::GetRuSpecs ناسازگارند -- byte="
                          << +row.ruAllocationByte);

        // خط 5-18 Algorithm 2: "allocate bigger RUs first" -- بزرگ‌ترین RU به
        // کاندیدی می‌رسد که (چون از قبل نزولی مرتب شده) بیشترین سیمبل را لازم دارد.
        std::sort(ruSpecs.begin(), ruSpecs.end(),
                  [](const HeRu::RuSpec& a, const HeRu::RuSpec& b) {
                      return HeRu::GetBandwidth(a.GetRuType()) > HeRu::GetBandwidth(b.GetRuType());
                  });

        Time tMuSdu = Time(0);
        std::vector<HeRu::RuSpec> assignment;
        assignment.reserve(n);

        for (std::size_t i = 0; i < n; ++i)
        {
            const HeRu::RuSpec& ru = ruSpecs[i];

            // یک TXVECTOR موقت فقط برای این ایستگاه، تا مدت تراکنش واقعی روی
            // این RU خاص را با CalculateTxDuration به‌دست بیاوریم (همان ترفندی
            // که RrMultiUserScheduler برای suTxVector هم استفاده می‌کند).
            WifiTxVector tempVector;
            tempVector.SetPreambleType(WIFI_PREAMBLE_HE_MU);
            tempVector.SetChannelWidth(m_allowedWidth);
            tempVector.SetHeMuUserInfo(sortedCandidates[i].staIt->aid,
                                       {ru, sortedCandidates[i].mcs, sortedCandidates[i].nss});

            Time dur = WifiPhy::CalculateTxDuration(sortedCandidates[i].mpduSize,
                                                    tempVector,
                                                    band,
                                                    sortedCandidates[i].staIt->aid);
            tMuSdu = std::max(tMuSdu, dur);
            assignment.push_back(ru);
        }

        uint32_t unusedRu = row.totalRu - static_cast<uint32_t>(n);

        // خط 25-33 Algorithm 2: کمترین T_MU-SDU؛ در تساوی، بیشترین RU آزاد
        bool isFirst = (best.chosenRuAllocationByte < 0);
        bool better = tMuSdu < best.tMuSdu;
        bool tie = (tMuSdu == best.tMuSdu) && (unusedRu > best.unusedRu);

        if (isFirst || better || tie)
        {
            best.chosenRuAllocationByte = row.ruAllocationByte;
            best.assignedRus = assignment;
            best.tMuSdu = tMuSdu;
            best.unusedRu = unusedRu;
        }
    }

    return best;
}

MultiUserScheduler::DlMuInfo
SraMultiUserScheduler::ComputeDlMuInfo()
{
    NS_LOG_FUNCTION(this);

    if (m_candidates.empty())
    {
        return DlMuInfo();
    }

    DlMuInfo dlMuInfo;
    std::swap(dlMuInfo.txParams.m_txVector, m_txParams.m_txVector);

    m_txParams.Clear();
    Time actualAvailableTime = (m_initialFrame ? Time::Min() : m_availableTime);

    for (auto& cand : m_candidates)
    {
        bool ret [[maybe_unused]] =
            GetHeFem(m_linkId)->TryAddMpdu(cand.mpdu, dlMuInfo.txParams, actualAvailableTime);
        NS_ASSERT_MSG(ret, "Weird that an MPDU does not meet constraints on the final TXVECTOR");
    }

    for (auto& cand : m_candidates)
    {
        // برای شروع فقط MPDU peek‌شده (بدون A-MSDU/A-MPDU aggregation) فرستاده
        // می‌شود. اگر لازم شد بعداً می‌توان aggregation را مثل RR اضافه کرد --
        // این محدودیت را در گزارش ذکر کن (throughput واقعی کمی کمتر از حالت
        // aggregation کامل خواهد بود).
        dlMuInfo.psduMap[cand.staIt->aid] = Create<WifiPsdu>(cand.mpdu, true);
    }

    return dlMuInfo;
}

MultiUserScheduler::UlMuInfo
SraMultiUserScheduler::ComputeUlMuInfo()
{
    NS_LOG_FUNCTION(this);
    // TODO (قدم بعدی، اختیاری): پیاده‌سازی UL MU با Trigger Frame، با همان RU
    // تخصیص‌یافته در آخرین DL MU (طبق فرض "cascade" مقاله). فعلاً این پروژه
    // فقط روی DL تمرکز دارد -- محدودیتی که باید در گزارش ذکر شود.
    return UlMuInfo{CtrlTriggerHeader(), WifiMacHeader(), WifiTxParameters()};
}

} // namespace ns3