<p align="center">
  <img src="../../app/res/deskport.svg" alt="DeskPort" width="128" height="128">
</p>

<h1 align="center">DeskPort</h1>

<p align="center">
  <a href="../../README.md">English</a> ·
  <a href="README.zh-CN.md">简体中文</a> ·
  <a href="README.zh-TW.md">繁體中文</a> ·
  <a href="README.ja.md">日本語</a> ·
  <a href="README.ko.md">한국어</a> ·
  <a href="README.de.md">Deutsch</a> ·
  <a href="README.es.md">Español</a> ·
  <a href="README.fr.md">Français</a><br>
  <a href="README.pt-BR.md">Português (Brasil)</a> ·
  <a href="README.ru.md">Русский</a> ·
  <a href="README.it.md">Italiano</a> ·
  <a href="README.nl.md">Nederlands</a> ·
  <a href="README.pl.md">Polski</a> ·
  <a href="README.tr.md">Türkçe</a> ·
  <a href="README.uk.md">Українська</a><br>
  <b>العربية</b> ·
  <a href="README.hi.md">हिन्दी</a> ·
  <a href="README.id.md">Bahasa Indonesia</a> ·
  <a href="README.ms.md">Bahasa Melayu</a> ·
  <a href="README.th.md">ไทย</a> ·
  <a href="README.vi.md">Tiếng Việt</a> ·
  <a href="README.bo.md">བོད་ཡིག</a>
</p>

> **[2.9.8 مستقر](https://github.com/keithxc/deskport/releases/tag/v2.9.8)** · [2.9.8](../releases/RELEASE_2.9.8.md)
>
> أقرن عميل DeskPort بمضيف DeskPort. لا يتوافق ربط الأجهزة في DeskPort مع إصدار Sunshine الأصلي على جهة المضيف أو مع إصدار Moonlight الأصلي على جهة العميل. تتضمن حزم المضيف الكاملة نسخة من مضيف Sunshine معدّلة خصيصًا لـ DeskPort.

<p align="center">
  مساحة عمل مستقلة لسطح المكتب البعيد، بعميل ومضيف خاصين بها.<br>
  أبقِ سطح المكتب البعيد جاهزًا في الخلفية، واجلبه إلى مساحة عملك الحالية بإجراء واحد،
  ثم أخفِه دون إعادة الاتصال.
</p>

<p align="center">
  <a href="https://github.com/keithxc/deskport/releases/tag/v2.9.8"><img alt="Desktop release" src="https://img.shields.io/badge/desktop-2.9.8-71e0c3"></a>
  <a href="https://apps.apple.com/us/app/deskport/id6812389978"><img alt="App Store" src="https://img.shields.io/badge/App%20Store-iPhone%20%26%20iPad%20%C2%B7%20%244.99-0a84ff?logo=apple&logoColor=white"></a>
  <a href="https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk"><img alt="Android 2.9.8 APK" src="https://img.shields.io/badge/Android-2.9.8%20APK-206d3a?logo=android&amp;logoColor=white"></a> <del>$4.99</del>
  <a href="../../LICENSE"><img alt="License" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
</p>

<!-- deskport-seo-links-start -->
<p align="center">
  <strong>الموقع والأدلة:</strong>
  <a href="https://keithxc.github.io/deskport/ar/">الموقع الرسمي</a> ·
  <a href="https://keithxc.github.io/deskport/ar/vs-moonlight-sunshine.html">مقارنة مع Moonlight + Sunshine / Apollo / Parsec / RustDesk</a> ·
  <a href="https://keithxc.github.io/deskport/ar/virtual-display.html">دليل الشاشات الافتراضية (macOS 5K / Linux Wayland / Windows)</a> ·
  <a href="https://keithxc.github.io/deskport/ar/terminal-browser.html">طرفية TUI دون تثبيت ومتصفح HTTPS</a>
</p>
<!-- deskport-seo-links-end -->

---

## الميزات الرئيسية

- **تطبيق سطح مكتب واحد للعرض والمشاركة.** Sunshine مدمج، والموافقة على الأجهزة، وبيانات اعتماد
  وإعدادات مستقلة؛ لا حاجة إلى تثبيت Sunshine منفصل لحزم المضيف على macOS وWindows وLinux
  (باستثناء Flatpak المخصص للعرض فقط).
- **مساحة عمل تتبع جهازك العميل.** حجم تكيّفي على مضيفات macOS وKDE المتوافقة، ودعم HiDPI،
  وتخطيطات محمولة رأسية/أفقية، وضبط الحجم لكل جهاز.
  تغييرات الحجم تعيد توصيل الفيديو لحظيًا؛ وليست تبديلًا سلسًا للمرمّز.
- **اختر سياسة شاشات المضيف.** شاشة رئيسية افتراضية مع نسخ الشاشات الأخرى، أو شاشة رئيسية افتراضية
  مع تعطيل الشاشات الأخرى، أو مساحة عمل ممتدة على المضيفات المؤهلة. يستعيد DeskPort التخطيط المحفوظ
  عند انتهاء الجلسة.
- **التنقل بين الأجهزة المصرّح بها.** تأكيد قبل الاستيلاء على جلسة نشطة؛ ويتلقى العميل المُزاح
  شرحًا موثّقًا لعملية الاستيلاء.
- **أبقِ عملك قريبًا.** أخفِ عارضًا متصلًا واستدعه، وحرّر الإدخال البعيد عند إخفائه، وافصل العرض
  بشكل مستقل عن المشاركة المحلية.
- **إعدادات محفوظة لكل حاسوب.** الصورة والصوت والإدخال وضبط سطح المكتب وتحرير العنوان تبقى مع الجهاز؛
  مع البطاقات والتثبيت والسمات والواجهات المترجمة.
- **مشاركة الحافظة عند الطلب.** يُحدَّث النص فورًا؛ وتُجلب الصور والملفات المدعومة عند الطلب بين
  أجهزة سطح المكتب المرتبطة التي وافقت على ذلك. راجع [نطاق الحافظة وحدودها](../CLIPBOARD.md).
- **تحكم أصلي على الأجهزة المحمولة.** يوفر iPhone/iPad وعميل Android إدخال اللمس ولوحة
  التتبع، وأدوات لوحة المفاتيح، والدخول المباشر إلى سطح المكتب البعيد.
- **تشغيل اختياري عند تسجيل الدخول واسترداد على macOS.** يتطلبان تسجيل دخول رسوميًا نشطًا وموافقة
  النظام؛ ولا يفتحان FileVault ولا يسجلان الدخول نيابةً عنك.

## معاينة الواجهة

لقطات من الواجهة الحالية مع أجهزة تجريبية اصطناعية. انقر على أي لوحة لعرض الصورة بالحجم الكامل؛
ولا تعني هذه المعاينات توفرًا في المتجر أو في إصدار.

| الأجهزة والمجموعات | إعدادات الشاشة لكل جهاز | الدليل المدمج |
| --- | --- | --- |
| [![الأجهزة والمجموعات](../media/devices.png)](../media/devices.png) | [![إعدادات الشاشة لكل جهاز](../media/device-settings.png)](../media/device-settings.png) | [![الدليل المدمج](../media/manual.png)](../media/manual.png) |

## المنصات المدعومة

اجتازت حزم macOS المحددة للإصدار 2.9.0 فحوص Developer ID وتوثيق Apple وGatekeeper بعد فك ZIP. في Windows جرى التحقق من الترقية عبر Setup وبدء التشغيل والخدمة/serverinfo وفحص Defender. تشمل فحوص Linux الحزم والأجهزة الافتراضية والحاويات وبدء التشغيل. لا تثبت هذه النتائج تحققًا كاملًا للبث على العتاد الفعلي أو الإدخال أو انتقالات العرض أو HDR أو الحافظة.

[VERIFICATION.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION.txt) · [VERIFICATION-linux.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION-linux.txt) · [PC_SUPPORT_MATRIX](../PC_SUPPORT_MATRIX.md)

| المنصة | الدور | حالة الإصدار | التنزيل |
| --- | --- | --- | --- |
| macOS Apple Silicon، macOS 26+ | عارض + مضيف + شاشة افتراضية أصلية | **2.9.8 مستقر**; يلزم توقيع Developer ID وتوثيق Apple | [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg) · Homebrew: `brew install --cask keithxc/tap/deskport` |
| Linux x86_64 | عارض + مضيف؛ مساحة عمل تكيّفية على مضيفات KWin وMutter وHyprland المؤهلة | **2.9.8 مستقر**: DEB وRPM وArch وAppImage وأرشيف محمول وNix | [الإصدار](https://github.com/keithxc/deskport/releases/tag/v2.9.8) · [دليل التثبيت](../LINUX_PACKAGES.md) |
| Linux x86_64 Flatpak | عارض فقط | **2.9.8 مستقر**، Freedesktop Platform 25.08 | [الإصدار](https://github.com/keithxc/deskport/releases/tag/v2.9.8) |
| iPhone / iPad، iOS/iPadOS 15+ | عميل فقط | App Store؛ تُختبر الإصدارات الأحدث بشكل منفصل في TestFlight | [App Store](https://apps.apple.com/us/app/deskport/id6812389978) |
| Android 8.0+ | عميل فقط | **2.9.8 (76)** · لم يكتمل الاختبار المغلق في Google Play | [تنزيل APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) |
| Windows x64 | عارض + مضيف + شاشة افتراضية | **2.9.8 مستقر**؛ Setup يتضمن المضيف، وZIP المحمول للعرض فقط؛ التطبيق والمثبّت غير موقّعين | [المثبّت](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-setup-full.exe) · [ZIP](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-portable-full.zip) |
| Linux ARM64 / Intel Mac | غير مؤهل | لا توجد حزمة إصدار متحقق منها | — |

> **تنبيه مكافحة الفيروسات على Windows:** قد تصنّف برامج مكافحة الفيروسات المكونات المساعدة لـ DeskPort على Windows خطأً كتهديد.
> لم نواجه ذلك في اختباراتنا. أبقِ Defender مفعّلًا؛ وإذا ظهر تحذير،
> فراجع تقرير التحقق الخاص بالإصدار و[سجل العينات](../WINDOWS_DEVELOPMENT.md#windows-antivirus-notice).

تتطلب حزم Linux الأصلية glibc 2.39 أو أحدث: Ubuntu 24.04+/Debian 13+ وFedora 44 وArch المحدّث.
يتضمن AppImage بيئة تشغيل خاصة لأسطح المكتب ذات glibc الأقدم؛ ومع ذلك تبقى قدرات الاستضافة رهينة
بتعريفات العتاد ودعم المؤلِّف. تتطلب الاستضافة بشاشة افتراضية على KDE إدخالات أذونات المؤلِّف. توفر الحزم
الأصلية/Nix إدخالات ثابتة؛ أما AppImage والإصدارات المحمولة فتسجّل مسار مساعد العرض الحالي تلقائيًا عند
بدء المشاركة. ولا يزال إدخال المضيف يتطلب أذونات الأجهزة. التطبيقات المحمولة لا تستضيف أسطح مكتب.
تعريف المصدر أو نجاح الترجمة البرمجية وحدهما لا يجعلان المنصة مدعومة.

## التثبيت

**macOS:** ثبّت عبر Homebrew Cask (`brew install --cask keithxc/tap/deskport`، يشمل أداة `deskport` CLI) أو افتح [ملف DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg)،
واسحب DeskPort إلى مجلد التطبيقات ثم افتحه. امنح أذونات تسجيل الشاشة وإمكانية الوصول لاستخدام ميزات
المضيف. لا حاجة إلى Nix أو Homebrew.

**Linux:** اختر [حزمة 2.9.8](https://github.com/keithxc/deskport/releases/tag/v2.9.8)
المناسبة لنظامك واتبع [الخطوات الخاصة بكل توزيعة أدناه](#تثبيت-linux-حسب-التوزيعة)،
بما في ذلك [متطلبات إدخال المضيف](../LINUX_PACKAGES.md#first-connection-and-hosting).
باستخدام Nix: `nix run --refresh github:keithxc/deskport/v2.9.8`.
يوفر Flatpak العرض فقط. يتضمن الإصدار [مجاميع SHA-256 الاختبارية](https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt) و[تقرير تحقق](https://github.com/keithxc/deskport/releases/download/v2.9.8/VERIFICATION.txt).

**Android 2.9.8 (76)** · ~~$4.99~~ · إلى حين اكتمال الاختبار المغلق في Google Play، يتوفر [APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) مؤقتًا على GitHub. تطبيقات الهاتف مغلقة المصدر، والمتاح هنا هو ملف التثبيت فقط.

يستخدم الإصدار 63 مفتاح توقيع Google Play نفسه، لذا يحتفظ التحديث إلى إصدار أحدث من المتجر بأجهزة الكمبيوتر المقترنة والإعدادات. إذا ثبّتَّ الإصدار 62 من GitHub، فيجب إلغاء تثبيته قبل تثبيت 63. يؤدي ذلك إلى مسح الإعدادات المحلية ويتطلب إقران أجهزة الكمبيوتر مجددًا.

**iPhone / iPad:** ثبّت [DeskPort من App Store](https://apps.apple.com/us/app/deskport/id6812389978).
التطبيق المحمول شراء مدفوع لمرة واحدة؛ راجع متجرك لمعرفة السعر المحلي الحالي. تبقى إصدارات سطح المكتب
مجانية ومفتوحة المصدر. تدعم المشتريات التوقيع وعتاد الاختبار واستمرار التطوير.

ابدأ المشاركة على مضيف DeskPort واختره في عميل DeskPort ثم وافق على الجهاز على المضيف. استخدم LAN أو VPN خاصًا بك مثل Tailscale؛ لا يوفر DeskPort خدمة حسابات أو أسطح مكتب مستضافة أو مرحّلًا أو نفقًا شبكيًا. تستخدم العناوين اليدوية الجديدة المنفذ `48989`؛ إن اختلف، أدخل المنفذ الظاهر في صفحة مشاركة المضيف.

السجل التاريخي: تبقى تغييرات [0.7.3](../releases/RELEASE_0.7.3.md) وحدود التحقق منه واستبدال حزم [0.7.4](../releases/RELEASE_0.7.4.md) في ملاحظاتها الأصلية؛ وليست نتائج تحقق للإصدار 2.9.8.

<details>
<summary>0.7.3 / 0.7.2</summary>

**0.7.3 مستقر:** يقدّم تحديث سطح المكتب هذا فهرس واجهة مشتركًا بـ 22 لغة إلى جانب ترجمات إضافية
لسطح المكتب القديم، وتبديل اللغة في المتصفح، والمشاركة في جلسات Windows المسجّل دخولها دون تكرار UAC،
وتحجيم النظام للشاشة الافتراضية، وإصلاحات بيئة تشغيل Linux، ومساحات عمل Hyprland/X11 محمية، وبدائل
احتياطية لحافظة Wayland، ومحرر إدخال (IME) محلي اختياري، وبطاقات أجهزة مربعة. راجع
[ملاحظات إصدار 0.7.3](../releases/RELEASE_0.7.3.md) لمعرفة النطاق الدقيق والفحوص المتبقية. تغطي فحوص الحزم
الدقيقة ثقة التوزيع على macOS، ومحتويات حزم Windows، وواجهة سطر الأوامر الأصلية، والفحص المحمي لمكافحة
الفيروسات، وسيناريوهات بيئة التشغيل/الحزم على Linux. وتحتفظ النتائج الأصلية ونتائج التكامل السابقة
بهويات مصادرها الأصلية.

**0.7.2 مستقر (تحقق تاريخي):** يجمع [إصدار سطح المكتب](https://github.com/keithxc/deskport/releases/tag/v0.7.2)
تحسينات تغيير الحجم والبث البعيد وتوفير البيانات وبيئة تشغيل Linux. تتضمن ملفاته الـ 21 الحزم والمصادر
المقابلة ومواد إعادة الربط وسجلات التحقق. راجع [ملاحظات إصدار 0.7.2](../releases/RELEASE_0.7.2.md).
اجتاز ملف AppImage النهائي فحصًا في جهاز افتراضي جديد بنظام Bazzite KDE Wayland مع تشغيل FUSE عادي
وبيئات تشغيل متطابقة للعارض/المساعد/الاسترداد وتنظيف متحقق منه؛ ويبقى القبول على معالج رسومي فعلي
وبث حقيقي منفصلًا.

اجتاز مثبّت Windows الترقية من 0.7.1 مع فحوص الحفاظ على الإعدادات والاقترانات. غطت فحوص الواجهة
الرسومية المحلية دون اتصال التشغيل من الاختصار، والإعدادات/حول، والإغلاق إلى شريط النظام، والاستدعاء،
والخروج. لم تُختبر إزالة التثبيت ولا القبول المخطط للبث/الإدخال الحقيقي. تسبب سباق تركيز في الأتمتة في
اتصال غير مقصود بمضيف مقترن مسبقًا؛ وأكدت الفحوص اللاحقة عدم وجود جلسات نشطة ولا حجز محجوز واستعادة
تخطيط الشاشات الأصلي. هذه الحادثة ليست قبولًا للبث، ولا تستطيع أدوات التشخيص إثبات عدم إرسال أي إدخال
بعيد. راجع ملاحظات الإصدار للنطاق الدقيق.

</details>

**المرشحات السابقة:** قدّم [0.7.2-rc.1](https://github.com/keithxc/deskport/releases/tag/v0.7.2-rc.1)
إعادة اتصال أسرع عند تغيير الحجم وانتقالات ضبابية وسحبًا أكثر سلاسة على macOS؛ وأضاف
[0.7.2-rc.2](https://github.com/keithxc/deskport/releases/tag/v0.7.2-rc.2)
إصلاحات AppImage لنظام Bazzite. وتحتفظ [ملاحظات rc.1](../releases/RELEASE_0.7.2-rc.1.md)
و[ملاحظات rc.2](../releases/RELEASE_0.7.2-rc.2.md) بنطاق التحقق السابق.

**الوصول عبر المتصفح:** تقدّم مضيفات سطح المكتب سطح مكتب بعيدًا عبر HTTPS برمز دخول صالح 30 ثانية،
واقتران اختياري للمتصفح لسبعة أيام، وحجم تكيّفي، وملء الشاشة. راجع [ملاحظات إصدار 0.7.1](../releases/RELEASE_0.7.1.md)
و[دليل المتصفح](../BROWSER_ACCESS.md). يتضمن AppImage بيئة glibc خاصة؛ وتحتفظ الحزم الأصلية بمتطلب glibc 2.39.

### تثبيت Linux حسب التوزيعة

تستهدف هذه التعليمات أنظمة سطح المكتب **x86_64** وتنزيلات إصدار **2.9.8**. تتطلب الحزم الأصلية glibc 2.39
أو أحدث. هذه تنزيلات من المشروع الأصلي وليست حزمًا من مستودع توزيعة خاص بـ DeskPort؛ ثبّت الإصدارات
المستقبلية بتنزيل الحزمة الجديدة والتحقق منها مجددًا.

يحتفظ AppImage 0.7.3 بإصلاحات بيئة التشغيل المحمولة واستعادة الشاشات وإنهاء العمليات والأذونات
والتشغيل عند تسجيل الدخول الخاصة بـ Bazzite/KDE Wayland [المشكلة #5](https://github.com/keithxc/deskport/issues/5)،
بما في ذلك منفذ خلفي صغير من Qt Wayland 6.4.2. هذا المنفذ خاص بـ AppImage؛ وتحتفظ الحزم الأصلية وFlatpak
ببيئة Qt الأساسية. اجتاز AppImage النهائي **0.7.3** تشغيل FUSE العادي وفحوص المساعد/بيئة التشغيل في جهاز
افتراضي جديد بنظام Bazzite KDE Wayland مع SELinux Enforcing ورسوميات برمجية. هذا لا يتحقق من معالج رسومي
فعلي أو بث حقيقي؛ راجع [نطاق تحقق 0.7.3](../releases/RELEASE_0.7.3.md#validation-boundary).

تُتابَع نتائج التثبيت والترقية والتراجع والإزالة والاحتفاظ بالإعدادات في أجهزة افتراضية كاملة في
[مصفوفة دورة حياة سطح المكتب](../LINUX_DESKTOP_ACCEPTANCE.md). لا يتحقق اختبار دخان لواجهة AppImage
الرسومية من عمليات الحزم الأصلية. ولا يتحقق تثبيت الحزمة وتشغيل الواجهة وحدهما من الالتقاط المباشر أو فك
ترميز الفيديو بالعتاد أو الإدخال البعيد أو جودة الصورة أو زمن الاستجابة.

يعيد الجهاز الافتراضي المحفوظ Ubuntu 26.04 GNOME إنتاج انهيار عند التشغيل في مكتبة VA-API Wayland الخاصة
الأقدم ضمن حزمة DEB 0.7.2 المنشورة. تعيد حزمة DEB 0.7.3 النهائية استخدام libva 2.23.0 المثبّتة في شجرتي بيئة
التشغيل الخاصتين وتعزل أدوات النظام عن تجاوزات مكتبات المضيف. واجتازت فحوص الواجهة/الواجهة البرمجية
والترقية في طبقة جديدة من ذلك الجهاز. بقيت الإعدادات الاصطناعية سليمة خلال التراجع وإزالة التثبيت؛ وأُعيد
إنتاج انهيار الإصدار القديم قبل الترقية وبعد التراجع. تحتفظ ملفات الإصدارات الحالية بتجزئاتها الأصلية.
يبقى بدء الالتقاط في GNOME وإنشاء المخرجات الافتراضية المتكرر فجوتين منفصلتين في القبول. كما يبقى KWin 6.3
في Debian 13 دون الحد الأدنى 6.6 المطلوب لمساعد العرض في المضيف.

| التوزيعة / سطح المكتب | طريقة التنزيل |
| --- | --- |
| Ubuntu 26.04 GNOME | DEB أو AppImage 2.9.8 |
| Debian 13 KDE | DEB، يُثبَّت عبر APT |
| Fedora 44 KDE | RPM، يُثبَّت عبر DNF |
| Arch Linux KDE | حزمة Arch محلية، تُثبَّت عبر `pacman -U` |
| Bazzite KDE | AppImage 2.9.8 |
| Omarchy / Hyprland | حزمة Arch محلية، تُثبَّت عبر `pacman -U` |

افتح طرفية في جلسة سطح المكتب المعتادة. يتحقق كل تسلسل أوامر من اسم الملف المُنزَّل بدقة مقابل
`SHA256SUMS.txt` الخاص بذلك الإصدار قبل التثبيت؛ ويجب أن يُبلغ المجموع الاختباري عن ذلك الملف بأنه `OK`.
غياب الإدخال أو عدم التطابق يوقف التسلسل.
شغّل DeskPort بعد التثبيت بصفتك مستخدمًا عاديًا.
قبل الترقية، أوقف المشاركة وأغلق نسخة DeskPort القديمة تمامًا باستخدام إجراء **خروج**، مثل قائمة شريط
النظام. قد يؤدي إغلاق النافذة إلى إخفائها فقط. ثم شغّل الإصدار المثبت حديثًا ليعمل الملف التنفيذي الجديد.

<details>
<summary><strong>Ubuntu 26.04 GNOME</strong> — التنزيل والتثبيت والتحديث والإزالة</summary>

نزّل [deskport_2.9.8_amd64.deb](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport_2.9.8_amd64.deb)،
ثم افتح طرفية في المجلد الذي يحتوي الملف:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport_2.9.8_amd64.deb" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo apt update &&
sudo apt install --reinstall ./deskport_2.9.8_amd64.deb &&
deskport
```

يثبّت APT التبعيات من مستودعات Ubuntu المهيأة. تحدد البادئة `./` الملف المُنزَّل. في المرات اللاحقة افتح
DeskPort من قائمة التطبيقات. للترقية، نزّل حزمة DEB المتوافقة التالية وتحقق من مجموعها الاختباري وكرر
`sudo apt install ./NEW_FILENAME.deb` باسم الملف الفعلي. أزل الحزمة المثبتة بالأمر `sudo apt remove deskport`.

يستوفي Ubuntu 24.04 أيضًا الحد الأدنى من glibc للحزمة الأصلية. يحتاج Ubuntu 22.04 إلى AppImage أو Flatpak
للعرض فقط أو بناء Nix/من المصدر مدعوم بشكل منفصل. تعتمد الاستضافة على GNOME على قدرات Mutter/الالتقاط
المثبتة؛ راجع [متطلبات العرض التكيّفي](../LINUX_ADAPTIVE_DISPLAY.md).

</details>

<details>
<summary><strong>Debian 13 KDE</strong> — التنزيل والتثبيت والتحديث والإزالة</summary>

نزّل [deskport_2.9.8_amd64.deb](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport_2.9.8_amd64.deb)،
ثم افتح طرفية في مجلد التنزيل:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport_2.9.8_amd64.deb" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo apt update &&
sudo apt install --reinstall ./deskport_2.9.8_amd64.deb &&
deskport
```

يحلّ APT تبعيات الحزمة. في المرات اللاحقة افتح DeskPort من قائمة التطبيقات. رقِّ بتنزيل حزمة DEB المتوافقة
التالية والتحقق منها ثم تثبيتها بالأمر `sudo apt install ./NEW_FILENAME.deb`. أزلها بالأمر
`sudo apt remove deskport`. لا يستوفي Debian 12 الحد الأدنى من glibc للحزمة الأصلية؛ استخدم AppImage أو
Flatpak للعرض فقط أو بناء Nix/من المصدر مدعومًا.

للاستضافة على KDE، راجع [متطلبات المؤلِّف والإدخال](../LINUX_PACKAGES.md#first-connection-and-hosting)
قبل بدء المشاركة.

</details>

<details>
<summary><strong>Fedora 44 KDE</strong> — التنزيل والتثبيت والتحديث والإزالة</summary>

نزّل [deskport-2.9.8.x86_64.rpm](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8.x86_64.rpm)،
ثم افتح طرفية في مجلد التنزيل:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8.x86_64.rpm" { print }' SHA256SUMS.txt | sha256sum --check - &&
if [ "$(rpm -q --queryformat '%{VERSION}' deskport 2>/dev/null)" = 2.9.8 ]; then
  sudo dnf reinstall ./deskport-2.9.8.x86_64.rpm
else
  sudo dnf install ./deskport-2.9.8.x86_64.rpm
fi &&
deskport
```

يحلّ DNF التبعيات من مستودعات Fedora المفعّلة. في المرات اللاحقة افتح DeskPort من قائمة التطبيقات. رقِّ
بتنزيل حزمة RPM المتوافقة التالية والتحقق منها ثم تثبيتها بالأمر `sudo dnf install ./NEW_FILENAME.rpm`.
أزلها بالأمر `sudo dnf remove deskport`. هذا المسار مخصص لـ Fedora العادي؛ استخدم تعليمات AppImage لـ Bazzite.
للاستضافة على KDE، راجع أيضًا [متطلبات المؤلِّف والإدخال](../LINUX_PACKAGES.md#first-connection-and-hosting).

</details>

<details>
<summary><strong>Arch Linux KDE</strong> — التنزيل والتثبيت والتحديث والإزالة</summary>

أكمل تحديث نظام Arch الكامل المعتاد، ثم نزّل
[deskport-2.9.8-x86_64.pkg.tar.zst](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8-x86_64.pkg.tar.zst).
افتح طرفية في مجلد التنزيل:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8-x86_64.pkg.tar.zst" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo pacman -U ./deskport-2.9.8-x86_64.pkg.tar.zst &&
deskport
```

يثبّت `pacman -U` الحزمة المحلية ويحلّ التبعيات من المستودعات المهيأة. في المرات اللاحقة افتح DeskPort من
قائمة التطبيقات. ثبّت الحزم المنزّلة مستقبلًا بالأمر `sudo pacman -U ./NEW_FILENAME.pkg.tar.zst` بعد التحقق
من مجاميعها الاختبارية. أزلها بالأمر `sudo pacman -R deskport`. لا يضيف هذا التنزيل DeskPort إلى المستودعات
الرسمية أو AUR.
للاستضافة على KDE، راجع أيضًا [متطلبات المؤلِّف والإدخال](../LINUX_PACKAGES.md#first-connection-and-hosting).

</details>

<details>
<summary><strong>Bazzite KDE</strong> — AppImage والتشغيل والإزالة</summary>

نزّل
[DeskPort-2.9.8-x86_64.AppImage](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-x86_64.AppImage).
أوقف المشاركة واستخدم **خروج** لإغلاق أي نسخة أقدم من DeskPort تمامًا؛ فقد يتركها إغلاق النافذة قيد
التشغيل. احفظ AppImage الجديد في موقع دائم قبل تفعيل التشغيل عند تسجيل الدخول:

```sh
mkdir -p "$HOME/Applications/DeskPort" &&
cd "$HOME/Applications/DeskPort" &&
curl --fail --location --output DeskPort-2.9.8-x86_64.AppImage https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-x86_64.AppImage &&
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "DeskPort-2.9.8-x86_64.AppImage" { print }' SHA256SUMS.txt | sha256sum --check - &&
chmod +x DeskPort-2.9.8-x86_64.AppImage &&
./DeskPort-2.9.8-x86_64.AppImage
```

شغّله كالمعتاد؛ لا حاجة إلى إزالة المكتبات المضمّنة أو نقلها. إذا كان التشغيل عند تسجيل الدخول يشير إلى
AppImage أقدم، فافتح الملف الجديد في مساره النهائي وحدّث التشغيل عند تسجيل الدخول. لاستخدام AppImage على
توزيعة x86_64 أخرى مدرجة، اتبع هذه الخطوات بدلًا من تثبيت حزمتها الأصلية.

يصف [دليل AppImage](https://docs.bazzite.gg/Installing_and_Managing_Software/AppImage/) في Bazzite أداة
Gear Lever للتكامل مع قائمة التطبيقات. إذا نقلت أداة التكامل الملف، فحدّث تشغيل DeskPort من موقعه النهائي
بعد ذلك. تتطلب الترقيات تنزيل AppImage الجديد والتحقق منه. لإزالته، عطّل تشغيل DeskPort عند تسجيل الدخول،
واخرج من DeskPort، واحذف الملف، وأزل أي إدخال في القائمة عبر أداة التكامل التي أنشأته. شغّل AppImage على
مضيف Bazzite لمشاركة سطح المكتب؛ فالتثبيت داخل Distrobox لا يوفر التكامل مع سطح مكتب المضيف. يوفر
Flatpak أدناه العرض فقط.

</details>

<details>
<summary><strong>Omarchy / Hyprland</strong> — حزمة Arch محلية ومتطلبات المضيف</summary>

أكمل تحديث نظام Omarchy المعتاد، ثم نزّل
[deskport-2.9.8-x86_64.pkg.tar.zst](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8-x86_64.pkg.tar.zst).
افتح طرفية في مجلد التنزيل:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8-x86_64.pkg.tar.zst" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo pacman -U ./deskport-2.9.8-x86_64.pkg.tar.zst &&
deskport
```

استخدم مشغّل التطبيقات في المرات اللاحقة. رقِّ بتنزيل حزمة Arch المحلية التالية والتحقق منها ثم تثبيتها
بالأمر `sudo pacman -U ./NEW_FILENAME.pkg.tar.zst`. أزلها بالأمر `sudo pacman -R deskport`. لا تجعل قائمة
حزم المستودع/AUR في Omarchy هذا التنزيل من GitHub حزمة مستودع.

تستخدم الاستضافة على Hyprland مخرجًا بلا شاشة مخصصًا. يدعم مصدر 0.7.3 سياسات النسخ وإيقاف الشاشات الأخرى
والتمديد عندما يمكن استعادة هوية الشاشات وحالة التشغيل بأمان؛ راجع [حجوزات شاشات Hyprland](../HYPRLAND_DISPLAY.md).
اتبع [دليل مضيف Omarchy/Hyprland](../CLI.md#omarchy-and-hyprland) لمتطلبات المؤلِّف النشط وإذن الالتقاط
وخدمة SSH. تحقق من إصدار Hyprland المثبت قبل تطبيق صيغة الأذونات. لا يهيئ تثبيت الحزمة وحده تسجيل دخول
غير مراقَب إلى سطح المكتب ولا يتحقق من بث عامل.

</details>

<details>
<summary><strong>بديل Flatpak</strong> — للعرض فقط، على الأنظمة المهيأة لـ Flatpak</summary>

نزّل [DeskPort-2.9.8-client-x86_64.flatpak](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-client-x86_64.flatpak)،
ثم افتح طرفية في مجلد التنزيل:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "DeskPort-2.9.8-client-x86_64.flatpak" { print }' SHA256SUMS.txt | sha256sum --check - &&
flatpak install --user --reinstall ./DeskPort-2.9.8-client-x86_64.flatpak &&
flatpak run io.github.keithxc.DeskPort
```

قد تنزّل الحزمة المحلية بيئة Freedesktop Platform 25.08. وهي توفر العرض فقط، دون استضافة DeskPort أو
تكامل مع خدمة تسجيل الدخول إلى سطح المكتب. ثبّت الحزم المنزّلة مستقبلًا بالأمر
`flatpak install --user --or-update ./NEW_FILENAME.flatpak` بعد التحقق من مجاميعها الاختبارية. أزلها بالأمر
`flatpak uninstall --user io.github.keithxc.DeskPort`. هذه حزمة من إصدار GitHub؛ ولا يتطلب التثبيت وجود
DeskPort على Flathub.

</details>

للاستضافة، استخدم الجلسة الرسومية المعتادة بعد تسجيل الدخول وهيّئ
[متطلبات الالتقاط والإدخال](../LINUX_PACKAGES.md#first-connection-and-hosting).
اختبر المشاركة مع عميل على شبكتك المحلية أو VPN المقصودة قبل تفعيل التشغيل الاختياري عند تسجيل الدخول.
لا يهيئ تثبيت الحزمة إمكانية الوصول عبر الشبكة ولا يمنح صلاحية إدخال المضيف. أوقف المشاركة واخرج من
DeskPort قبل إزالة الحزمة؛ وعطّل التشغيل عند تسجيل الدخول إن كنت فعّلته. تحتفظ إزالة الحزمة بإعدادات
DeskPort في مجلدك الرئيسي.

### التوفر في مستودعات Linux

| القناة | الحالة | التثبيت |
| --- | --- | --- |
| حزم إصدارات GitHub | 2.9.8 مستقر | نزّل الحزمة المناسبة لتوزيعتك أعلاه |
| Nix flake من المشروع | 2.9.8 مستقر | `nix run --refresh github:keithxc/deskport/v2.9.8` |
| AUR `deskport-bin` | الوصفة مختبرة؛ النشر متوقف بسبب إيقاف تسجيل الحسابات الجديدة | [ابنِ الوصفة محليًا](../LINUX_PACKAGES.md#arch-linux-and-aur) |
| Nixpkgs `deskport` | [PR #572043](https://github.com/NixOS/nixpkgs/pull/572043) مُقدَّم للمراجعة؛ لم يُدمج | استخدم flake المشروع حتى يُضمَّن |
| مستودعات Arch الرسمية / Flathub | غير مدرج | استخدم تنزيلات الإصدارات؛ Flatpak للعرض فقط |

تُثبَّت حزمة Arch القابلة للتنزيل بالأمر `pacman -U`؛ ولا تجعل `pacman -S deskport` متاحًا. وبالمثل، لا يجعل
flake المشروع `pkgs.deskport` متاحًا في Nixpkgs. إدخال المضيف وأذونات الالتقاط وإعداد الجدار الناري منفصلة
عن تثبيت التطبيق؛ راجع [دليل التثبيت على Linux](../LINUX_PACKAGES.md#nixos-and-nix).

## مقارنة بمنتجات مشابهة

هذه مقارنة لسير العمل والمنصات تم التحقق منها وفق الوثائق الرسمية المرتبطة بتاريخ **2026-12-31**، وليست قياساً للكمون أو جودة الصورة. قد تتغير الميزات والحدود.

| المعيار | DeskPort | Moonlight + Sunshine | Apollo (تفريع Sunshine) | Parsec | RustDesk |
| --- | --- | --- | --- | --- | --- |
| سير العمل الأساسي | مساحة عمل بعيدة دائمة، إخفاء واستدعاء باختصار واحد، تحجيم متكيف وتسليم آمن للجلسة | بث ألعاب وسطح مكتب منخفض الكمون عبر تطبيقي عميل ومضيف منفصلين | بث من Windows مع شاشات افتراضية لكل عميل (عملاء Moonlight/Artemis) | سطح مكتب بعيد تفاعلي وتعاون جماعي | تحكم بعيد عام ودعم تقني |
| مضيفو سطح المكتب | macOS Apple Silicon و Linux x86_64 و Windows x64 و ARM64 (تطبيق واحد؛ Flatpak للعرض فقط) | Windows و macOS و Linux و FreeBSD وفق قيود كل نظام | Windows فقط (كمضيف) | Windows و macOS؛ لا يمكن لـ Linux الاستضافة | Windows و macOS و Linux |
| الشاشة الافتراضية والتحجيم | مدمجة في macOS (5K Quartz) و Linux Wayland (KWin/Mutter/Hyprland) و Windows VDD مع استعادة الترتيب | تتطلب تعريفات خارجية أو سكربتات أو قطع HDMI وهمية حسب النظام | تعريف شاشة افتراضية مدمج لنظام Windows لكل عميل | شاشات افتراضية على Windows/macOS (متعددة في الخطط المدفوعة) | خيارات شاشة فعلية/خصوصية أساسية دون تدفق شاشة افتراضية موحد |
| متصفح / طرفية دون تثبيت | متصفح HTTPS WebRTC مدمج (:48992) + طرفية TUI (Kitty/Sixel/24-bit عبر connect.sh / connect.ps1) | يتطلب تثبيت تطبيق Moonlight | يتطلب عميل Moonlight أو Artemis | عميل ويب على متصفحات Chromium المدعومة (يتطلب حساباً) | عميل ويب اختياري ذاتي الاستضافة أو Pro |
| عملاء الجوال | تطبيق أصلي لـ iPhone/iPad (App Store) و Android APK باللمس ولوحة اللمس ولوحة مفاتيح PC | iOS/iPadOS و Android (Moonlight) | Android (Artemis) وعملاء Moonlight | Android فقط؛ لا يوجد عميل iOS/iPadOS | iOS/iPadOS و Android (iOS للعرض فقط) |
| الإعداد والاقتران | تثبيت واحد لسطح المكتب (عارض + مضيف)؛ موافقة محلية وتأكيد الاستحواذ | تثبيت وإعداد Sunshine منفصلاً ثم اقتران Moonlight برمز PIN | تثبيت Apollo على Windows ثم اقتران Artemis/Moonlight | حساب Parsec السحابي والتطبيق | خوادم ID/توجيه عامة أو خادم hbbs/hbbr ذاتي |
| الشبكة والخصوصية | اتصال مباشر عبر LAN أو VPN خاص بك (Tailscale/WireGuard)؛ بلا حساب سحابي أو وسيط | بث ذاتي الاستضافة عبر LAN/VPN خاص بك | بث ذاتي الاستضافة عبر LAN/VPN خاص بك | حساب Parsec وبنية إشارات سحابية | وسيط عام أو خادم OSS/Pro ذاتي الاستضافة |
| المصدر والترخيص | سطح مكتب/TUI/ويب مجاني GPL-3.0 (+ بند No Claude للمساهمات الأصلية)؛ تطبيقات جوال مدفوعة منفصلة | عملاء ومضيف مفتوحو المصدر | مضيف مفتوح المصدر (GPL-3.0) | برمجيات مملوكة وخدمة تجارية | عميل وخادم OSS مفتوحان؛ فئة Pro تجارية |

<!-- deskport-seo-cmp-link -->
المقارنة الكاملة والأسئلة الشائعة على الموقع: [مقارنة DeskPort مع Moonlight + Sunshine و Apollo و Parsec و RustDesk](https://keithxc.github.io/deskport/ar/vs-moonlight-sunshine.html).

المصادر: [Moonlight](https://moonlight-stream.org/)،
[تثبيت Sunshine ودعم المنصات](https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html), [Apollo](https://github.com/ClassicOldSong/Apollo)،
[عملاء RustDesk](https://rustdesk.com/docs/en/client/)،
[الاستضافة الذاتية لـ RustDesk](https://rustdesk.com/docs/en/self-host/)،
[توافق منصات Parsec](https://support.parsec.app/hc/en-us/articles/32381568346644-Hardware-and-Software-Compatibility)،
[إعداد Parsec على Linux](https://support.parsec.app/hc/en-us/articles/32381552552340-Install-Parsec-App-on-Linux).
حدود منصات DeskPort الحالية مذكورة أعلاه؛ ولا يعني هذا الجدول تكافؤ الميزات على كل نظام تشغيل أو أفضلية
أداء مقيسة.

راجع [ملاحظات إصدار 2.9.8](../releases/RELEASE_2.9.8.md) و[البنية](../ARCHITECTURE.md) و[خارطة الطريق](../ROADMAP.md).

## البناء والتشغيل على Linux

مع تفعيل Nix وflakes:

```sh
git clone https://github.com/keithxc/deskport.git
cd deskport
nix build
./result/bin/deskport
```

تبعيات المصدر الخارجية للعارض مضمّنة في المستودع؛ أما النواة المشتركة ومدخلات بناء Nix فتبقى تبعيات
خارجية مثبّتة الإصدار. يجب على البناءات الأصلية تهيئة `shared/deskport-core`. راجع [docs/VENDORED.md](../VENDORED.md).
لإعداد SSH وإدارة المضيف المحلي ومتطلبات VPS وOmarchy/Hyprland، راجع [دليل سطر الأوامر](../CLI.md).
يتحقق `deskport doctor` من متطلبات الاستضافة؛ ويفحص `deskport status --json` النسخة العاملة دون فتح نافذة.
يعرض `nix run . -- --help`

لبناء أصلي قابل للتعديل:

```sh
git submodule update --init shared/deskport-core
nix develop
mkdir -p build
cd build
qmake ../moonlight-qt.pro CONFIG+=disable-prebuilts
make -j4
./app/deskport
```

تبقى أسماء ملفات المشروع الأصلي دون تغيير لتسهيل مراجعة هذا التفرع.

## ما الذي يختلف عن Moonlight؟

- مضيف Sunshine مدمج مع الموافقة على الأجهزة والاستيلاء والإعدادات لكل جهاز.
- تبقى الجلسات متصلة أثناء إخفاء العارض؛ استدعه من شريط النظام/شريط القوائم.
- وصول عبر المتصفح بـ HTTPS تقدّمه مضيفات سطح المكتب.
- ملف تنفيذي منفصل `deskport`، ونطاق إعدادات Qt باسم `DeskPort`، ومعرّف تطبيق Linux
  `io.github.keithxc.DeskPort`.
- بث في نافذة وتحكم بالمؤشر المطلق افتراضيًا.
- كتم الصوت عند فقدان التركيز؛ وتعطيل تحسين الألعاب وفأرة ذراع التحكم ووضع وحدات التحكم المتعددة
  وإدخال ذراع التحكم في الخلفية وحالة Discord افتراضيًا.
- لا مطالبات تحديث من Moonlight الأصلي لهذا التطبيق المستقل.
- بيئة Nix مقفلة وسير عمل لبناء Linux.

توفر واجهة سطح المكتب صفحات للأجهزة والمشاركة والإعدادات، مع اختيار اللغة وأذونات مضيف منفصلة. يُبقي
إغلاق العارض الجلسة متاحة ويفتح قائمة الأجهزة. يعرض الجهاز النشط خيار العودة إلى سطح المكتب؛ وتعرض الأجهزة
الأخرى التفاصيل حتى تُفصل الجلسة الحالية. ثبّت الأجهزة كثيرة الاستخدام واختر قائمة مضغوطة أو بطاقات.
يتبع المظهر النظام، مع إمكانية فرض الوضع الفاتح أو الداكن.

## نطاق المنصات

راجع [جدول المنصات](#المنصات-المدعومة) أعلاه لمعرفة حالة الإصدار لكل منصة. تغطي إصدارات سطح المكتب
macOS Apple Silicon وLinux x86_64 وWindows x64 كعارض ومضيف معًا؛ أما التطبيقات المحمولة فعملاء فقط.

دعم العميل ودعم المضيف منفصلان: مضيف Mac لا يتطلب عميل DeskPort على Mac. يتطلب فك الترميز بالعتاد
والإدخال المباشر وجودة الصورة وزمن الاستدعاء اختبارًا في جلسات حقيقية؛ ونجاح البناء لا يثبتها.

## المرحلة التالية

إبقاء جلسة واحدة متصلة عبر **50 دورة إخفاء/إظهار**، وإظهار النافذة على مساحة العمل الحالية، وإعادة
الإدخال المحلي بموثوقية. قياس زمن الإطار الجديد واستهلاك الموارد في الخلفية بشكل منفصل عن ظهور النافذة.

راجع [خارطة الطريق](../ROADMAP.md) لمعايير القبول والميزات المؤجلة، و[ملاحظات المشروع الأصلي](../UPSTREAM.md)
للمنشأ وحدود الصيانة.

## التحقق

```sh
nix build
python3 scripts/deskport-smoke.py ./result
```

يستخدم اختبار الدخان مجلدات إعدادات/ذاكرة مؤقتة XDG مؤقتة ومنصة Qt خارج الشاشة. ولا يقترن بمضيف ولا يبدأ
بثًا ولا يحقن إدخالًا.

## عناصر التحكم اليومية في سطح المكتب

يُبقي إغلاق النافذة DeskPort قيد التشغيل في شريط النظام/شريط القوائم. استخدم **فتح DeskPort** لاستدعائه،
أو **فصل العارض** لإنهاء الاتصال الحالي فقط، أو **الخروج من DeskPort** لإيقاف الخدمة. تستمر المشاركة
المحلية عند إغلاق العارض.

مشاركة الحافظة للنص العادي والتقاط اختصارات النظام مفعّلتان افتراضيًا على كلا الجهازين المرتبطين. تُطبَّق
تغييرات الإعدادات بعد إعادة الاتصال. تُشارَك النسخ الجديدة فقط، حتى 1 ميبيبايت. تُجلب الصور والملفات المدعومة
عند الطلب بين أجهزة سطح المكتب المتوافقة التي وافقت على ذلك؛ راجع [الحدود](../CLIPBOARD.md). في وضع مؤشر
سطح المكتب، يتبع توجيه لوحة المفاتيح المؤشر داخل الفيديو النشط.
**Ctrl+Alt+Shift+Z** يحرر الإدخال؛
**Ctrl+Alt+Shift+Q** يفصل العارض. انقر داخله لاستعادة الإدخال بعد التحرير الصريح. تعتمد الاختصارات المحجوزة
للنظام على مؤلِّف سطح المكتب.

يتطلب التشغيل عند تسجيل الدخول والاسترداد جلسة تسجيل دخول رسومية نشطة. راجع
[فحوص القبول والقيود](../INPUT_SERVICE_ACCEPTANCE.md) قبل الاعتماد على حاسوب للوصول غير المراقَب.

## الترخيص والإسناد

DeskPort مشتق مستقل من [Moonlight Qt](https://github.com/moonlight-stream/moonlight-qt)، مبني في الأصل على
الإصدار v6.1.0. وهو ليس إصدارًا رسميًا من Moonlight أو Sunshine. يوفر Moonlight أساس البث؛ و[Sunshine](https://github.com/LizardByte/Sunshine)
مدمج في حزم المضيف لأنظمة macOS وWindows وLinux (باستثناء Flatpak المخصص للعرض فقط) ويوفّره حزمة Nix على
Linux. تبقى خدمات Sunshine المثبتة منفصلة مستقلة.

GPL-3.0-or-later؛ راجع [LICENSE](../../LICENSE) وإشعارات المصدر المحفوظة وترخيص كل تبعية مضمّنة مدرجة في
[docs/VENDORED.md](../VENDORED.md). الوثائق الأصلية محفوظة في [README.upstream.md](README.upstream.md).

### التشخيص والملاحظات

سجلات التشخيص مفعّلة افتراضيًا. أعد إنتاج المشكلة، ثم أنشئ ملف ZIP للسجلات وافتح مسودة مشكلة على GitHub.
راجع ملف ZIP قبل إرفاقه: مشكلات GitHub عامة، ولا يرفع DeskPort أو يرسل أي شيء نيابةً عنك. راجع
[بيانات التشخيص وحدودها](../DIAGNOSTICS.md).
