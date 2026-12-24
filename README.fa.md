<div dir="rtl">

<div align="center">

# پیاده‌سازی زمان‌بند VoIP (الگوریتم SRA) و کنترل پذیرش (CAC) روی IEEE 802.11ax در NS-3

**پیاده‌سازی مستقل و سطح‌ بسته (Packet-Level) از زیرکلاس سفارشی `SraMultiUserScheduler` (`ns3::MultiUserScheduler`) و کنترل پذیرش تماس (CAC) در `ns-3.40`**

<p>
  <a href="README.md">🇬🇧 English</a> &nbsp;|&nbsp;
  <a href="README.fa.md"><b>🇮🇷 فارسی (Persian)</b></a>
</p>

<p>
  <img src="https://img.shields.io/badge/NS--3-3.40-blue?style=flat-square" alt="NS-3 3.40">
  <img src="https://img.shields.io/badge/Wi--Fi%206-IEEE%20802.11ax-00A8E8?style=flat-square" alt="Wi-Fi 6 802.11ax">
  <img src="https://img.shields.io/badge/Language-C%2B%2B-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++">
  <img src="https://img.shields.io/badge/License-MIT-green?style=flat-square" alt="MIT License">
</p>

</div>

---

## فهرست مطالب

- [معرفی پروژه](#معرفی-پروژه)
- [معماری پیاده‌سازی‌شده](#معماری-پیاده‌سازی‌شده)
- [یافته‌های دیباگ و محدودیت ns-3.40](#یافته‌های-دیباگ-و-محدودیت-ns-340)
- [جدول نگاشت تخصیص RU (کانال ۲۰ مگاهرتز)](#جدول-نگاشت-تخصیص-ru-کانال-۲۰-مگاهرتز)
- [ساختار مخزن](#ساختار-مخزن)
- [نحوه ساخت و اجرا](#نحوه-ساخت-و-اجرا)
- [نتایج شبیه‌سازی و یافته‌های کلیدی](#نتایج-شبیه‌سازی-و-یافته‌های-کلیدی)
- [محدودیت‌های پژوهش](#محدودیت‌های-پژوهش)
- [منابع و استناد](#منابع-و-استناد)
- [نویسنده و لایسنس](#نویسنده-و-لایسنس)

---

## معرفی پروژه

این پروژه الگوریتم‌های پیشنهادی مقاله **Estepa و همکاران (۲۰۲۴)** — شامل زمان‌بند و تخصیص منابع (**SRA**) و کنترل پذیرش تماس (**CAC**) — را به‌صورت مستقل و از پایه در سطح **Packet-Level** درون شبیه‌ساز **`ns-3.40`** پیاده‌سازی کرده است.

برخلاف کد پایتونی منتشرشده توسط نویسندگان مقاله (که یک شبیه‌ساز تحلیلی-فرمولی بدون مدل‌سازی رقابت کانال و صف‌بندی واقعی است)، این پیاده‌سازی مستقیماً از کلاس پایه **`ns3::MultiUserScheduler`** ارث‌بری می‌کند و با ترافیک واقعی UDP، پشته کامل IP، صف‌های چهارگانه **EDCA** (`AC_VO`، `AC_VI`، `AC_BE`، `AC_BK`)، پس‌نشینی تصادفی، توافق Block-Ack و **FlowMonitor** اجرا می‌شود.

---

## معماری پیاده‌سازی‌شده

### ۱. انتخاب و مرتب‌سازی نزولی کاندیداها — الگوریتم ۱ (`src/sra-multi-user-scheduler.cc`)
- بررسی هر دو شناسه ترافیک صف `AC_VO` (**TID 6 و TID 7**) در متد `TrySendingDlMuPpdu()`.
- تخمین زمان ارسال هر ایستگاه با استفاده از تابع `WifiPhy::CalculateTxDuration()`.
- مرتب‌سازی نزولی (`O(N log N)`) برای گروه‌بندی بسته‌های سنگین‌تر و کاهش اتلاف ناشی از Padding.
- انتخاب حداکثر **۹ کاندید** برای هر فریم چندکاربره ۲۰ مگاهرتزی (`HE MU PPDU`).

### ۲. جستجوی بهینه تخصیص RU — الگوریتم ۲ (`ChooseRuAllocation`)
- پیمایش تمام **۱۲ ترکیب استاندارد تخصیص RU** در کانال ۲۰ مگاهرتز با پیچیدگی ثابت `O(1)`.
- تخصیص حریصانه بزرگ‌ترین RUها به کندترین/حجیم‌ترین بسته‌ها.
- انتخاب طرحی که کمترین `T_MU-SDU` را بدهد (با شرط تساوی‌شکن بیشترین `unusedRu` برای اشتراک‌گذاری با ترافیک BE).

### ۳. کنترل پذیرش تماس — الگوریتم ۳ (`src/voip-ax-scenario.cc`)
- پیاده‌سازی تابع `CacAdmit()` پیش از نصب جریان VoIP هر ایستگاه جدید.
- تخمین بدترین حالت نسبت `T_VO / T_cycle` با بودجه زمانی کالیبره‌شده `300 µs` و مقایسه با آستانه `α` (پیش‌فرض `0.75`).
- پشتیبانی از دو کدک **G.711** (`160 B / 20 ms`، مدت PPDU برابر `71.2 µs` در `HeMcs7`) و **G.729** (`20 B / 20 ms`، مدت PPDU برابر `57.6 µs` در `HeMcs7`) روی صف `AC_VO` در کنار یک ایستگاه دانلود اشباع‌کننده `100 Mbps`.

### حالت‌های مقایسه‌ای پشتیبانی‌شده
- **`sra`**: زمان‌بند سفارشی `SraMultiUserScheduler`
- **`rr`**: زمان‌بند رسمی `RrMultiUserScheduler` (مرجع **MU-RR**)
- **`su`**: حالت تک‌کاربره پیش‌فرض EDCA (مرجع **SU**)

---

## یافته‌های دیباگ و محدودیت ns-3.40

در طول توسعه پروژه، دو چالش فنی اساسی شناسایی، دیباگ و مستند شدند (شرح کامل در [`docs/technical_report.pdf`](docs/technical_report.pdf)):

### ۱. باگ نگاشت صف `AC_VO`
در اجراهای اولیه، تمام بسته‌های VoIP روی `TID 0` (`AC_BE`) قرار می‌گرفتند. پس از رد شدن سه فرضیه (`Socket::SetIpTos()`، `Socket::SetPriority()` و `SocketPriorityTag`)، بررسی نمونه رسمی `examples/wireless/wifi-multi-tos.cc` دو علت اصلی را نشان داد:
1. مقدار ToS باید از طریق **`InetSocketAddress::SetTos()`** و *پیش از* ارسال آدرس به `OnOffHelper` تنظیم شود.
2. مقدار صحیح ToS برای صف **`AC_VO` برابر `0xC0`** است (نه `0xB8` که مربوط به صف ویدیو `AC_VI` است؛ `0x70` برای `AC_BE` و `0x28` برای `AC_BK`).

پس از اصلاح، صحت کل زنجیره (`ToS → AC_VO → Block-Ack → Algorithm 1 & 2`) با لاگ اجرای واقعی تأیید شد:

<div dir="ltr">

```text
Chosen RU allocation byte=192 unusedRu=0 T_MU-SDU=+314.4us
```

</div>

### ۲. محدودیت تأییدشده سطح PHY در `ns-3.40` (`he-phy.cc:447`)
پس از اجرای موفق زمان‌بند، شبیه‌سازی با خطای زیر در مسیر دریافت لایه PHY متوقف می‌شد:

<div dir="ltr">

```text
NS_ASSERT failed, cond="event->GetEndTime() == Simulator::Now()" file=he-phy.cc, line=447
```

</div>

- **باگ مستقل «کاربر شبح» (Ghost User) در کد ما رفع شد:** در صورت رد شدن کاندید توسط `TryAddMpdu()`، اطلاعات او با `.erase(cand.staIt->aid)` از `m_txVector` پاک می‌شود و یک گارد `count < 2` برای بازگشت به `SU_TX` اضافه شد تا از تفسیر اشتباه تک‌کاربره `RU242` به‌عنوان MU-MIMO جلوگیری شود.
- **آزمایش کنترلی:** بررسی backtrace با `gdb` نشان داد کد این پروژه در پشته فراخوانی لحظه کرش حضور ندارد. اجرای همان سناریو با زمان‌بند **رسمی `RrMultiUserScheduler`** — حتی با نرخ ثابت `HeMcs7` — دقیقاً همان `NS_ASSERT` را بازتولید کرد.
- **نتیجه‌گیری:** نتایج کمّی نهایی بر پایه حالت پایدار **`SU`** (یکی از سه سناریوی مقایسه‌ای اصلی مقاله) گردآوری شد و صحت منطقی **SRA** به‌طور مستقل با شواهد لاگ تأیید گردید؛ این یافته با پژوهش **Memoona و Kim (۲۰۲۵)** درباره نیاز OFDMA در NS-3 به اعتبارسنجی مجزا همسو است.

---

## جدول نگاشت تخصیص RU (کانال ۲۰ مگاهرتز)

۱۲ الگوی استاندارد IEEE 802.11ax در کانال ۲۰ مگاهرتز، تطبیق‌یافته با مقدار `ruAllocationByte` در `he-ru.cc`:

| ردیف مقاله | `RU242` | `RU106` | `RU52` | `RU26` | مجموع RU | مقدار `ruAllocation` در NS-3 |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| ۱ | ۰ | ۰ | ۰ | ۹ | ۹ | `0` |
| ۲ | ۰ | ۰ | ۱ | ۷ | ۸ | `1` |
| ۳ | ۰ | ۰ | ۲ | ۵ | ۷ | `3` |
| ۴ | ۰ | ۰ | ۳ | ۳ | ۶ | `7` |
| ۵ | ۰ | ۰ | ۴ | ۱ | ۵ | `15` |
| ۶ | ۰ | ۱ | ۲ | ۰ | ۳ | `16` |
| ۷ | ۰ | ۱ | ۰ | ۵ | ۶ | `32` |
| ۸ | ۰ | ۱ | ۱ | ۳ | ۵ | `40` |
| ۹ | ۰ | ۱ | ۲ | ۱ | ۴ | `56` |
| ۱۰ | ۰ | ۲ | ۰ | ۰ | ۲ | `96` |
| ۱۱ | ۰ | ۰ | ۴ | ۰ | ۴ | `112` |
| ۱۲ | ۱ | ۰ | ۰ | ۰ | ۱ | `192` |

---

## ساختار مخزن

<div dir="ltr">

```text
.
├── src/
│   ├── sra-multi-user-scheduler.h     # هدر کلاس SraMultiUserScheduler و جدول RU
│   ├── sra-multi-user-scheduler.cc    # الگوریتم‌های ۱ و ۲، رفع باگ Ghost User و گارد SU_TX
│   └── voip-ax-scenario.cc            # سناریوی 802.11ax، الگوریتم CAC و FlowMonitor
├── results/
│   ├── results_su.csv                 # نتایج SU (N = 2..28 برای G.711 و G.729)
│   └── results_su_dense.csv           # نتایج پیمایش متراکم SU (N = 1..50)
├── docs/
│   ├── images/
│   │   └── scheduler_comparison.webp  # مقایسه مرجع تحلیلی با نتایج سطح بسته SU
│   └── technical_report.pdf           # گزارش فنی کامل پروژه (۴۲ صفحه)
├── .gitignore
├── LICENSE                            # لایسنس MIT
├── README.md                          # مستندات انگلیسی
└── README.fa.md                       # مستندات فارسی
```

</div>

---

## نحوه ساخت و اجرا

۱. فایل‌های سورس را در یک زیرپوشه از `ns-3.40/scratch/` کپی کنید:

<div dir="ltr">

```bash
mkdir -p ~/ns-3.40/scratch/voip-ax
cp src/sra-multi-user-scheduler.h ~/ns-3.40/scratch/voip-ax/
cp src/sra-multi-user-scheduler.cc ~/ns-3.40/scratch/voip-ax/
cp src/voip-ax-scenario.cc ~/ns-3.40/scratch/voip-ax/
```

</div>

۲. از ریشه `ns-3.40` اجرا کنید:

<div dir="ltr">

```bash
# اجرای پایدار SU (مبنای نتایج کمّی گزارش)
./ns3 run "voip-ax-scenario --nVoip=20 --scheduler=su --codec=g711 --alpha=0.75"

# مشاهده لاگ دیباگ تخصیص RU توسط الگوریتم‌های ۱ و ۲ در SRA
NS_LOG="SraMultiUserScheduler=debug" ./ns3 run "voip-ax-scenario --nVoip=9 --scheduler=sra --codec=g711"

# اجرای زمان‌بند رسمی MU-RR (آزمایش کنترلی خطای he-phy.cc:447)
./ns3 run "voip-ax-scenario --nVoip=3 --scheduler=rr --codec=g711"
```

</div>

### پارامترهای خط فرمان (CLI)

| پارامتر | مقدار پیش‌فرض | توضیح |
| :--- | :---: | :--- |
| `--nVoip` | `10` | تعداد ایستگاه‌های VoIP (پیش از اعمال CAC) |
| `--codec` | `g711` | نوع کدک (`g711` یا `g729`) |
| `--scheduler` | `sra` | نوع زمان‌بند (`sra` \| `rr` \| `su`) |
| `--alpha` | `0.75` | آستانه کنترل پذیرش تماس (CAC) |
| `--enableCac` | `true` | فعال یا غیرفعال کردن CAC |

---

## نتایج شبیه‌سازی و یافته‌های کلیدی

<p align="center">
  <img src="docs/images/scheduler_comparison.webp" alt="مقایسه زمان‌بندهای VoIP در IEEE 802.11ax" width="900">
  <br>
  <em>مقایسه منحنی‌های مرجع تحلیلی مقاله (MU-VO / MU-RR / SU) با نتایج سطح بسته SU در NS-3.</em>
</p>

### پیمایش اصلی (`N = 2–28` — [`results/results_su.csv`](results/results_su.csv))
- **رشد تأخیر**: تقریباً خطی از **`0.666 ms`** (`N=2`) تا **`14.666 ms`** (`N=28`) برای G.711 (و برای G.729 تقریباً مشابه: `0.670 ms` تا `14.630 ms`).
- **گرسنگی ایرتایم (Air-Time Starvation)**: گذردهی BE تا `N=20` روی **`102.7 Mbps`** ثابت می‌ماند و در `N=28` حدود **`۱۷٪`** افت می‌کند (`85.6 Mbps`).

### پیمایش متراکم تا اشباع (`N = 1–50` — [`results/results_su_dense.csv`](results/results_su_dense.csv))
سه رژیم رفتاری کلاسیک شبکه‌های CSMA/CA را نشان می‌دهد:
1. **رژیم خطی پایدار (`N ≈ 1–30`)**: افزایش ملایم تأخیر از `~0.4 ms` تا `~18 ms`؛ شروع افت BE حوالی `N ≈ 23` و سقوط بیش از ۵۰٪ تا `N=33`.
2. **جهش ناگهانی اشباع (`N ≈ 34–37`)**: جهش نزدیک به ۸ برابری تأخیر در G.711 از `~18 ms` به **`>140 ms`** در `N=37` (و حدود `134 ms` در G.729).
3. **ناپایداری فوق‌اشباع (`N > 37`)**: نوسان شدید به‌دلیل تصادم‌ها و پس‌نشینی نمایی (G.711 بین `48` تا `219 ms`؛ G.729 تا اوج **`385 ms`** در `N=50`).

### راستی‌آزمایی متقابل با مقاله مرجع
نتایج سطح بسته SU در NS-3 از نظر مرتبه بزرگی و روند رشد کاملاً با مدل تحلیلی مقاله هم‌راستاست (حدود `۱.۵` برابر بالاتر، به‌دلیل لحاظ رقابت واقعی کانال و پس‌نشینی تصادفی).

---

## محدودیت‌های پژوهش

- مقایسه کمّی انتها‌به‌انتهای `SRA` و `MU-RR` روی DL-OFDMA به‌علت خطای تأییدشده `he-phy.cc:447` در `ns-3.40` متوقف شده است.
- مسیر آپلینک `ComputeUlMuInfo()` (فریم تحریک Trigger Frame) و اشتراک‌گذاری Multi-TID بین `VO` و `BE` در یک فریم HE MU PPDU به‌عنوان کار آینده در نظر گرفته شده‌اند.
- معیار ساده `VO Air-Time Ratio` تنها مدت PPDU را محاسبه می‌کند (کران پایین، بدون سربار `ACK`/`SIFS`/`DIFS`/backoff).
- نرخ ثابت `HeMcs7`، ترافیک CBR (بدون VAD)، تقارن UL/DL و نبود ایستگاه Legacy یا گره پنهان فرض شده است.

---

## منابع و استناد

<div dir="ltr">

1. **R. Estepa, M. Davis, V. Mayor, and A. Estepa**, *"Supporting VoIP communication in IEEE 802.11ax networks: A new admission control and scheduling resource allocation scheme,"* **Computer Communications**, vol. 224, pp. 225–241, 2024. DOI: [`10.1016/j.comcom.2024.06`](https://doi.org/10.1016/j.comcom.2024.06)
2. **Memoona and S. W. Kim**, *"Performance and simulation analysis of 802.11ax OFDMA in contention-driven scenarios,"* **PeerJ Computer Science**, vol. 11, p. e2687, 2025. DOI: [`10.7717/peerj-cs.2687`](https://doi.org/10.7717/peerj-cs.2687)

```bibtex
@article{estepa2024supporting,
  author  = {Estepa, R. and Davis, M. and Mayor, V. and Estepa, A.},
  title   = {Supporting {VoIP} communication in {IEEE 802.11ax} networks: A new admission control and scheduling resource allocation scheme},
  journal = {Computer Communications},
  volume  = {224},
  pages   = {225--241},
  year    = {2024},
  doi     = {10.1016/j.comcom.2024.06}
}
```

</div>

---

## نویسنده و لایسنس

- **نویسنده:** نیما ناظمی — *درس شبکه‌های چندرسانه‌ای، تابستان ۱۴۰۵ (۲۰۲۶)*
- **گزارش فنی:** [`docs/technical_report.pdf`](docs/technical_report.pdf) (۴۲ صفحه)
- **لایسنس:** این پروژه تحت مجوز [MIT License](LICENSE) منتشر شده است.

</div>
