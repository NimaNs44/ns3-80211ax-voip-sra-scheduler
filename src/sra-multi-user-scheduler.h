#ifndef SRA_MULTI_USER_SCHEDULER_H
#define SRA_MULTI_USER_SCHEDULER_H

#include "ns3/he-ru.h"
#include "ns3/multi-user-scheduler.h"

#include <list>
#include <vector>

namespace ns3
{


struct RuAllocationRow
{
    uint32_t paperRowIndex;   
    uint8_t ruAllocationByte; 
    uint32_t totalRu;         
};

static const RuAllocationRow kRuAllocationTable[] = {
    {1, 0, 9},
    {2, 1, 8},
    {3, 3, 7},
    {4, 7, 6},
    {5, 15, 5},
    {6, 16, 3},
    {7, 32, 6},
    {8, 40, 5},
    {9, 56, 4},
    {10, 96, 2},
    {11, 112, 4},
    {12, 192, 1},
};


class SraMultiUserScheduler : public MultiUserScheduler
{
  public:
    static TypeId GetTypeId();
    SraMultiUserScheduler();
    ~SraMultiUserScheduler() override;

  protected:
    void DoDispose() override;
    void DoInitialize() override;

  private:
    // --- سه متد مجازی خالص اجباری MultiUserScheduler ---
    TxFormat SelectTxFormat() override;
    DlMuInfo ComputeDlMuInfo() override;
    UlMuInfo ComputeUlMuInfo() override;

    /// معادل TrySendingDlMuPpdu در RR، اما با منطق SRA (مرتب‌سازی+تخصیص RU مقاله)
    virtual TxFormat TrySendingDlMuPpdu();

    void NotifyStationAssociated(uint16_t aid, Mac48Address address);
    void NotifyStationDeassociated(uint16_t aid, Mac48Address address);

    /// اطلاعات پایه هر ایستگاه associated
    struct MasterInfo
    {
        uint16_t aid;
        Mac48Address address;
    };

    /**
     * اطلاعات هر کاندید در فریم MU جاری -- معادل عناصر آرایه P_VO مقاله،
     * به‌همراه MCS/Nss (لازم برای محاسبه دقیق مدت تراکنش با هر RU).
     */
    struct VoCandidateInfo
    {
        std::list<MasterInfo>::iterator staIt;
        Ptr<WifiMpdu> mpdu;
        uint32_t mpduSize; //!< اندازه MPDU به بایت (برای CalculateTxDuration)
        uint8_t mcs;       //!< مقدار MCS این ایستگاه (از GetDataTxVector)
        uint8_t nss;       //!< تعداد جریان فضایی
        Time refDuration;  //!< مدت تخمینی اولیه (با RU242 کل کانال) -- فقط برای رتبه‌بندی نسبی
        HeRu::RuSpec assignedRu; //!< بعد از ChooseRuAllocation پر می‌شود
    };

    /// خروجی جستجوی Algorithm 2 برای یک گروه از کاندیدها (یک MU frame)
    struct AllocationResult
    {
        int chosenRuAllocationByte = -1;
        std::vector<HeRu::RuSpec> assignedRus; //!< هم‌ترازِ ورودی cands (به همان ترتیب)
        Time tMuSdu = Time::Max();
        uint32_t unusedRu = 0;
    };

    /**
     * معادل get_allocation (Algorithm 2 مقاله): برای گروهی از کاندیدها که
     * از قبل نزولی بر اساس refDuration مرتب شده‌اند، بهترین ردیف
     * kRuAllocationTable را با محاسبه دقیق مدت واقعی هر تخصیص پیدا می‌کند.
     */
    AllocationResult ChooseRuAllocation(const std::vector<VoCandidateInfo>& sortedCandidates) const;

    std::list<MasterInfo> m_staListVo;         //!< ایستگاه‌های associated (پیگیری صف VO)
    std::vector<VoCandidateInfo> m_candidates; //!< کاندیدهای نهایی فریم MU جاری

    uint8_t m_nStations{9}; //!< حداکثر کاربر در هر MU frame (طبق مقاله: 9 با central-26)
    WifiTxParameters m_txParams;
};

} // namespace ns3

#endif /* SRA_MULTI_USER_SCHEDULER_H */