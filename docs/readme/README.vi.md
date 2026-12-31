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
  <a href="README.ar.md">العربية</a> ·
  <a href="README.hi.md">हिन्दी</a> ·
  <a href="README.id.md">Bahasa Indonesia</a> ·
  <a href="README.ms.md">Bahasa Melayu</a> ·
  <a href="README.th.md">ไทย</a> ·
  <b>Tiếng Việt</b> ·
  <a href="README.bo.md">བོད་ཡིག</a>
</p>

> **[2.9.8 ổn định](https://github.com/keithxc/deskport/releases/tag/v2.9.8)** · [2.9.8](../releases/RELEASE_2.9.8.md)
>
> Ghép đôi ứng dụng khách DeskPort với máy chủ DeskPort. Tính năng liên kết thiết bị DeskPort không tương thích với Sunshine nguyên bản ở phía máy chủ hoặc Moonlight nguyên bản ở phía ứng dụng khách. Gói máy chủ đầy đủ đi kèm phiên bản Sunshine đã được điều chỉnh cho DeskPort.

<p align="center">
  Không gian làm việc máy tính từ xa độc lập với thiết bị khách và máy chủ riêng.<br>
  Giữ máy tính từ xa luôn sẵn sàng ở chế độ nền, đưa nó lên không gian làm việc hiện tại chỉ với
  một thao tác và cất đi mà không cần kết nối lại.
</p>

<p align="center">
  <a href="https://github.com/keithxc/deskport/releases/tag/v2.9.8"><img alt="Desktop release" src="https://img.shields.io/badge/desktop-2.9.8-71e0c3"></a>
  <a href="https://apps.apple.com/us/app/deskport/id6812389978"><img alt="App Store" src="https://img.shields.io/badge/App%20Store-iPhone%20%26%20iPad%20%C2%B7%20%244.99-0a84ff?logo=apple&logoColor=white"></a>
  <a href="https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk"><img alt="Android 2.9.8 APK" src="https://img.shields.io/badge/Android-2.9.8%20APK-206d3a?logo=android&amp;logoColor=white"></a> <del>$4.99</del>
  <a href="../../LICENSE"><img alt="License" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
</p>

<!-- deskport-seo-links-start -->
<p align="center">
  <strong>Trang web & hướng dẫn:</strong>
  <a href="https://keithxc.github.io/deskport/vi/">Trang web chính thức</a> ·
  <a href="https://keithxc.github.io/deskport/vi/vs-moonlight-sunshine.html">so với Moonlight + Sunshine / Apollo / Parsec / RustDesk</a> ·
  <a href="https://keithxc.github.io/deskport/vi/virtual-display.html">Hướng dẫn màn hình ảo (macOS 5K / Linux Wayland / Windows)</a> ·
  <a href="https://keithxc.github.io/deskport/vi/terminal-browser.html">Terminal TUI không cài đặt & trình duyệt HTTPS</a>
</p>
<!-- deskport-seo-links-end -->

---

## Tính năng chính

- **Một ứng dụng máy tính để xem và chia sẻ.** Tích hợp sẵn Sunshine, phê duyệt thiết bị, thông tin xác thực
  và cài đặt độc lập; các gói máy chủ macOS, Windows và Linux không cần cài Sunshine riêng (trừ Flatpak chỉ để xem).
- **Không gian làm việc theo sát thiết bị khách.** Kích thước thích ứng trên máy chủ macOS và KDE tương thích,
  HiDPI, bố cục di động dọc/ngang và tinh chỉnh kích thước cho từng thiết bị.
  Thay đổi kích thước sẽ kết nối lại video trong giây lát; đây không phải chuyển bộ mã hóa liền mạch.
- **Chọn chính sách màn hình của máy chủ.** Màn hình chính ảo với các màn hình khác được nhân bản, màn hình
  chính ảo với các màn hình khác bị tắt, hoặc không gian làm việc mở rộng trên máy chủ hỗ trợ. DeskPort khôi phục
  bố cục đã lưu khi phiên kết thúc.
- **Chuyển giữa các thiết bị được ủy quyền.** Xác nhận trước khi tiếp quản một phiên đang hoạt động; thiết bị
  khách bị thay thế nhận được lời giải thích tiếp quản đã xác thực.
- **Công việc luôn trong tầm tay.** Ẩn và gọi lại trình xem đang kết nối, nhả đầu vào từ xa khi bị ẩn, và ngắt
  xem độc lập với chia sẻ cục bộ.
- **Lưu cài đặt theo từng máy tính.** Hình ảnh, âm thanh, đầu vào, tinh chỉnh màn hình và chỉnh sửa địa chỉ đi
  kèm thiết bị; thẻ, ghim, chủ đề và giao diện bản địa hóa.
- **Chia sẻ bảng tạm khi cần.** Văn bản cập nhật ngay; hình ảnh và tệp được hỗ trợ được lấy theo yêu cầu giữa
  các máy tính đã liên kết và đồng ý tham gia. Xem [phạm vi và giới hạn bảng tạm](../CLIPBOARD.md).
- **Điều khiển di động gốc.** iPhone/iPad và ứng dụng Android hỗ trợ cảm ứng/bàn di chuột,
  điều khiển bàn phím và vào thẳng máy tính từ xa.
- **Tùy chọn khởi động khi đăng nhập và khôi phục trên macOS.** Cần phiên đăng nhập đồ họa đang hoạt động và sự
  chấp thuận của hệ thống; không mở khóa FileVault hay đăng nhập thay bạn.

## Xem trước giao diện

Ảnh chụp giao diện hiện tại với các thiết bị minh họa giả lập. Nhấp vào một ô để xem ảnh kích thước đầy đủ;
các bản xem trước này không có nghĩa là đã có trên cửa hàng hay trong bản phát hành.

| Thiết bị và nhóm | Cài đặt màn hình theo thiết bị | Hướng dẫn tích hợp |
| --- | --- | --- |
| [![Thiết bị và nhóm](../media/devices.png)](../media/devices.png) | [![Cài đặt màn hình theo thiết bị](../media/device-settings.png)](../media/device-settings.png) | [![Hướng dẫn tích hợp](../media/manual.png)](../media/manual.png) |

## Nền tảng được hỗ trợ

Các gói macOS 2.9.0 chính xác đã vượt qua kiểm tra Developer ID, công chứng Apple và Gatekeeper sau khi giải nén ZIP. Trên Windows, đã kiểm tra nâng cấp bằng Setup, khởi động, dịch vụ/serverinfo và quét Defender. Kiểm tra Linux bao gồm gói, máy ảo, bộ chứa và khởi động. Đây không phải xác nhận toàn diện việc truyền luồng trên phần cứng thật, nhập liệu, chuyển đổi màn hình, HDR hay bảng nhớ tạm.

[VERIFICATION.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION.txt) · [VERIFICATION-linux.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION-linux.txt) · [PC_SUPPORT_MATRIX](../PC_SUPPORT_MATRIX.md)

| Nền tảng | Vai trò | Trạng thái phát hành | Tải xuống |
| --- | --- | --- | --- |
| macOS Apple Silicon, macOS 26+ | Trình xem + máy chủ + màn hình ảo gốc | **2.9.8 ổn định**; yêu cầu chữ ký Developer ID và công chứng Apple | [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg) · Homebrew: `brew install --cask keithxc/tap/deskport` |
| Linux x86_64 | Trình xem + máy chủ; không gian làm việc thích ứng trên máy chủ KWin, Mutter và Hyprland đủ điều kiện | **2.9.8 ổn định**: DEB, RPM, Arch, AppImage, gói di động và Nix | [Bản phát hành](https://github.com/keithxc/deskport/releases/tag/v2.9.8) · [hướng dẫn cài đặt](../LINUX_PACKAGES.md) |
| Linux x86_64 Flatpak | Chỉ trình xem | **2.9.8 ổn định**, Freedesktop Platform 25.08 | [Bản phát hành](https://github.com/keithxc/deskport/releases/tag/v2.9.8) |
| iPhone / iPad, iOS/iPadOS 15+ | Chỉ thiết bị khách | App Store; bản mới hơn được thử riêng trên TestFlight | [App Store](https://apps.apple.com/us/app/deskport/id6812389978) |
| Android 8.0+ | Chỉ thiết bị khách | **2.9.8 (76)** · Đang thử nghiệm kín trên Google Play | [Tải APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) |
| Windows x64 | Trình xem + máy chủ + màn hình ảo | **2.9.8 ổn định**; Setup kèm máy chủ, ZIP di động chỉ để xem; ứng dụng và bộ cài chưa ký | [Bộ cài](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-setup-full.exe) · [ZIP](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-portable-full.zip) |
| Linux ARM64 / Intel Mac | Chưa đủ điều kiện | Chưa có gói phát hành được xác minh | — |

> **Lưu ý về phần mềm diệt virus trên Windows:** phần mềm diệt virus có thể nhận nhầm các thành phần hỗ trợ Windows của DeskPort là mối đe dọa.
> Chúng tôi chưa gặp trường hợp này khi tự kiểm thử. Hãy giữ Defender bật; nếu xuất hiện cảnh báo,
> hãy xem báo cáo xác minh của bản phát hành và [lịch sử mẫu](../WINDOWS_DEVELOPMENT.md#windows-antivirus-notice).

Gói Linux gốc cần glibc 2.39 trở lên: Ubuntu 24.04+/Debian 13+, Fedora 44, Arch mới nhất. AppImage kèm môi trường
chạy riêng cho máy dùng glibc cũ hơn; khả năng làm máy chủ vẫn phụ thuộc trình điều khiển phần cứng và hỗ trợ của
trình tổng hợp. Làm máy chủ với màn hình ảo trên KDE cần các mục cấp quyền của trình tổng hợp. Gói gốc/Nix cung cấp
mục cố định; AppImage và bản di động tự động đăng ký đường dẫn trình hỗ trợ hiển thị hiện tại khi bắt đầu chia sẻ.
Đầu vào trên máy chủ vẫn cần quyền thiết bị. Ứng dụng di động không làm máy chủ.
Chỉ có định nghĩa mã nguồn hoặc biên dịch thành công không có nghĩa là nền tảng được hỗ trợ.

## Cài đặt

**macOS:** Cài bằng Homebrew Cask (`brew install --cask keithxc/tap/deskport`, kèm CLI `deskport`) hoặc mở [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg),
kéo DeskPort vào Applications rồi mở. Cấp quyền Ghi màn hình và Trợ năng để dùng tính năng máy chủ. Không cần Nix
hay Homebrew.

**Linux:** chọn [gói 2.9.8](https://github.com/keithxc/deskport/releases/tag/v2.9.8)
cho hệ thống của bạn và làm theo [các bước theo bản phân phối bên dưới](#cài-đặt-linux-theo-bản-phân-phối),
bao gồm [yêu cầu về đầu vào của máy chủ](../LINUX_PACKAGES.md#first-connection-and-hosting).
Với Nix: `nix run --refresh github:keithxc/deskport/v2.9.8`.
Flatpak chỉ hỗ trợ xem. Bản phát hành kèm [mã kiểm tra SHA-256](https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt) và [báo cáo xác minh](https://github.com/keithxc/deskport/releases/download/v2.9.8/VERIFICATION.txt).

**Android 2.9.8 (76)** · ~~$4.99~~ · Trong khi chờ hoàn tất thử nghiệm kín trên Google Play, [APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) được cung cấp tạm thời trên GitHub. Mã nguồn của các ứng dụng di động không được công khai. Tại đây chỉ phân phối tệp cài đặt.

Bản dựng 63 dùng cùng khóa ký ứng dụng với Google Play. Khi cập nhật lên phiên bản mới hơn từ Play, các máy tính đã ghép đôi và các thiết lập sẽ được giữ lại. Nếu đã cài bản dựng 62 từ GitHub, bạn cần gỡ bản đó trước khi cài bản 63. Các thiết lập cục bộ sẽ bị xóa và bạn phải ghép đôi lại với máy tính.

**iPhone / iPad:** cài [DeskPort từ App Store](https://apps.apple.com/us/app/deskport/id6812389978).
Ứng dụng di động là giao dịch mua trả phí một lần; xem giá địa phương hiện tại trên cửa hàng của bạn. Bản máy tính
vẫn miễn phí và mã nguồn mở. Tiền mua giúp duy trì việc ký mã, phần cứng thử nghiệm và phát triển tiếp tục.

Bắt đầu chia sẻ trên máy chủ DeskPort, chọn máy chủ trong thiết bị khách DeskPort và phê duyệt thiết bị trên máy chủ. Dùng LAN hoặc VPN riêng như Tailscale; DeskPort không cung cấp dịch vụ tài khoản, máy tính được lưu trữ, chuyển tiếp hay đường hầm mạng. Địa chỉ nhập tay mới dùng cổng `48989`; nếu khác, hãy nhập cổng hiển thị trên trang chia sẻ của máy chủ.

Lịch sử: thay đổi và giới hạn kiểm tra của [0.7.3](../releases/RELEASE_0.7.3.md), cùng việc thay gói của [0.7.4](../releases/RELEASE_0.7.4.md), được giữ trong ghi chú gốc; đây không phải kết quả xác nhận 2.9.8.

<details>
<summary>0.7.3 / 0.7.2</summary>

**0.7.3 ổn định:** bản cập nhật này mang đến danh mục giao diện dùng chung cho 22 ngôn ngữ cùng các bản dịch máy
tính kiểu cũ bổ sung, chuyển ngôn ngữ trong trình duyệt, chia sẻ trong phiên Windows đã đăng nhập mà không phải qua
UAC lặp lại, co giãn hệ thống cho màn hình ảo, sửa lỗi môi trường chạy Linux, không gian làm việc Hyprland/X11 có
bảo vệ, phương án dự phòng cho bảng tạm Wayland, IME cục bộ tùy chọn và thẻ thiết bị hình vuông. Xem
[ghi chú phát hành 0.7.3](../releases/RELEASE_0.7.3.md) để biết phạm vi chính xác và các kiểm tra còn lại. Kiểm tra gói
chính xác bao gồm độ tin cậy phân phối trên macOS, nội dung gói Windows, CLI gốc và quét diệt virus có bảo vệ, cùng
các tình huống môi trường chạy/gói trên Linux. Kết quả gốc và tích hợp trước đây giữ nguyên danh tính mã nguồn ban đầu.

**0.7.2 ổn định (xác minh trước đây):** [bản phát hành máy tính](https://github.com/keithxc/deskport/releases/tag/v0.7.2)
kết hợp các cải tiến về thay đổi kích thước, truyền phát từ xa, tiết kiệm dữ liệu và môi trường chạy Linux. 21 tệp
gồm gói, mã nguồn tương ứng, tài liệu liên kết lại và hồ sơ xác minh. Xem [ghi chú phát hành 0.7.2](../releases/RELEASE_0.7.2.md).
AppImage cuối cùng đã vượt qua kiểm tra trong máy ảo Bazzite KDE Wayland mới với khởi động FUSE bình thường, môi
trường chạy trình xem/trình hỗ trợ/khôi phục khớp nhau và dọn dẹp đã được xác minh; nghiệm thu trên GPU thật và
truyền phát thật vẫn tách riêng.

Windows Setup đã vượt qua nâng cấp từ 0.7.1 với kiểm tra giữ nguyên cấu hình và ghép nối. Kiểm tra GUI cục bộ khi
ngắt mạng bao gồm mở từ lối tắt, Settings/About, đóng xuống khay, gọi lại và Quit. Gỡ cài đặt và nghiệm thu truyền
phát/đầu vào thật theo kế hoạch chưa được kiểm thử. Một lỗi tranh chấp tiêu điểm trong tự động hóa đã gây ra kết nối
ngoài ý muốn tới một máy chủ đã ghép nối; các kiểm tra sau đó xác nhận không có phiên hoạt động, không có lượt thuê
được giữ và bố cục màn hình ban đầu đã được khôi phục. Sự cố này không phải nghiệm thu truyền phát, và chẩn đoán không
thể chứng minh rằng không có đầu vào từ xa nào được gửi. Xem ghi chú phát hành để biết phạm vi chính xác.

</details>

**Các bản ứng viên trước:** [0.7.2-rc.1](https://github.com/keithxc/deskport/releases/tag/v0.7.2-rc.1)
mang đến kết nối lại nhanh hơn khi đổi kích thước, chuyển cảnh làm mờ và kéo thả mượt hơn trên macOS;
[0.7.2-rc.2](https://github.com/keithxc/deskport/releases/tag/v0.7.2-rc.2)
bổ sung bản sửa AppImage cho Bazzite. [Ghi chú rc.1](../releases/RELEASE_0.7.2-rc.1.md)
và [ghi chú rc.2](../releases/RELEASE_0.7.2-rc.2.md) giữ nguyên phạm vi xác minh trước đó.

**Truy cập qua trình duyệt:** máy chủ cung cấp màn hình từ xa qua HTTPS với mã đăng nhập 30 giây, ghép nối trình
duyệt tùy chọn trong bảy ngày, kích thước thích ứng và toàn màn hình. Xem [ghi chú phát hành 0.7.1](../releases/RELEASE_0.7.1.md)
và [hướng dẫn trình duyệt](../BROWSER_ACCESS.md). AppImage kèm môi trường glibc riêng; gói gốc vẫn yêu cầu glibc 2.39.

### Cài đặt Linux theo bản phân phối

Các hướng dẫn này dành cho hệ thống máy tính **x86_64** và các tệp tải xuống của bản **2.9.8**. Gói gốc cần glibc
2.39 trở lên. Đây là tệp tải từ dự án gốc, không phải gói từ kho của bản phân phối dành cho DeskPort; hãy cài các bản
sau bằng cách tải và xác minh lại gói mới.

AppImage 0.7.3 giữ các bản sửa về môi trường chạy di động, khôi phục màn hình, kết thúc tiến trình, quyền và khởi
động khi đăng nhập cho Bazzite/KDE Wayland [issue #5](https://github.com/keithxc/deskport/issues/5), bao gồm một bản
backport nhỏ từ Qt Wayland 6.4.2. Backport này chỉ áp dụng cho AppImage; gói gốc và Flatpak giữ môi trường Qt cơ
bản. AppImage **0.7.3** cuối cùng đã vượt qua khởi động FUSE bình thường và kiểm tra trình hỗ trợ/môi trường chạy
trong máy ảo Bazzite KDE Wayland mới với SELinux Enforcing và đồ họa phần mềm. Điều này không xác minh GPU thật hay
truyền phát thật; xem [phạm vi xác minh 0.7.3](../releases/RELEASE_0.7.3.md#validation-boundary).

Kết quả cài đặt, nâng cấp, quay lui, gỡ bỏ và giữ cấu hình trên máy ảo đầy đủ được theo dõi trong
[ma trận vòng đời máy tính](../LINUX_DESKTOP_ACCEPTANCE.md). Kiểm thử khói GUI của AppImage không xác minh các
thao tác với gói gốc. Chỉ cài gói và mở GUI không xác minh việc chụp trực tiếp, giải mã video bằng phần cứng, đầu vào
từ xa, chất lượng hình ảnh hay độ trễ.

Máy ảo Ubuntu 26.04 GNOME được giữ lại tái hiện lỗi sập khi khởi động trong thư viện VA-API Wayland riêng cũ hơn của
gói DEB 0.7.2 đã phát hành. DEB 0.7.3 cuối cùng dùng libva 2.23.0 được ghim phiên bản trong cả hai cây môi trường chạy
riêng và cô lập tiện ích hệ thống khỏi việc ghi đè thư viện của máy chủ. Gói đã vượt qua kiểm tra GUI/API và nâng cấp
trên một lớp phủ mới của máy ảo đó. Cấu hình giả lập vẫn nguyên vẹn qua quay lui và gỡ cài đặt; lỗi sập của bản cũ được
tái hiện trước khi nâng cấp và sau khi quay lui. Các tệp phát hành hiện có giữ nguyên mã băm gốc. Khởi động chụp màn
hình trên GNOME và tạo đầu ra ảo lặp lại vẫn là những khoảng trống nghiệm thu riêng. KWin 6.3 của Debian 13 cũng vẫn
thấp hơn mức tối thiểu 6.6 của trình hỗ trợ hiển thị trên máy chủ.

| Bản phân phối / môi trường | Cách tải |
| --- | --- |
| Ubuntu 26.04 GNOME | DEB hoặc AppImage 2.9.8 |
| Debian 13 KDE | DEB, cài bằng APT |
| Fedora 44 KDE | RPM, cài bằng DNF |
| Arch Linux KDE | Gói Arch cục bộ, cài bằng `pacman -U` |
| Bazzite KDE | AppImage 2.9.8 |
| Omarchy / Hyprland | Gói Arch cục bộ, cài bằng `pacman -U` |

Mở terminal trong phiên làm việc bình thường. Mỗi chuỗi lệnh đối chiếu đúng tên tệp đã tải với `SHA256SUMS.txt` của
bản phát hành đó trước khi cài; mã kiểm tra phải báo tệp đó là `OK`. Thiếu mục hoặc không khớp sẽ dừng chuỗi lệnh.
Sau khi cài, hãy chạy DeskPort bằng tài khoản người dùng thường.
Trước khi nâng cấp, dừng chia sẻ và thoát hoàn toàn phiên bản DeskPort cũ bằng lệnh **Quit**, chẳng hạn từ menu khay.
Đóng cửa sổ có thể chỉ ẩn nó. Sau đó mở phiên bản mới cài để tệp thực thi mới được chạy.

<details>
<summary><strong>Ubuntu 26.04 GNOME</strong> — tải, cài đặt, cập nhật và gỡ bỏ</summary>

Tải [deskport_2.9.8_amd64.deb](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport_2.9.8_amd64.deb),
rồi mở terminal trong thư mục chứa tệp đó:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport_2.9.8_amd64.deb" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo apt update &&
sudo apt install --reinstall ./deskport_2.9.8_amd64.deb &&
deskport
```

APT cài các phụ thuộc từ kho Ubuntu đã cấu hình. Tiền tố `./` chọn tệp đã tải. Những lần sau, mở DeskPort từ menu
ứng dụng. Để nâng cấp, tải gói DEB tương thích tiếp theo, xác minh mã kiểm tra và chạy lại
`sudo apt install ./NEW_FILENAME.deb` với tên tệp thực tế. Gỡ gói bằng `sudo apt remove deskport`.

Ubuntu 24.04 cũng đáp ứng mức glibc tối thiểu của gói gốc. Ubuntu 22.04 cần AppImage, Flatpak chỉ để xem hoặc bản
dựng Nix/từ mã nguồn được hỗ trợ riêng. Làm máy chủ trên GNOME phụ thuộc vào khả năng Mutter/chụp màn hình đã cài;
xem [yêu cầu hiển thị thích ứng](../LINUX_ADAPTIVE_DISPLAY.md).

</details>

<details>
<summary><strong>Debian 13 KDE</strong> — tải, cài đặt, cập nhật và gỡ bỏ</summary>

Tải [deskport_2.9.8_amd64.deb](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport_2.9.8_amd64.deb),
rồi mở terminal trong thư mục tải xuống:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport_2.9.8_amd64.deb" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo apt update &&
sudo apt install --reinstall ./deskport_2.9.8_amd64.deb &&
deskport
```

APT giải quyết phụ thuộc của gói. Những lần sau, mở DeskPort từ menu ứng dụng. Nâng cấp bằng cách tải và xác minh
gói DEB tương thích tiếp theo rồi cài bằng `sudo apt install ./NEW_FILENAME.deb`. Gỡ bằng `sudo apt remove deskport`.
Debian 12 không đáp ứng mức glibc tối thiểu của gói gốc; hãy dùng AppImage, Flatpak chỉ để xem hoặc bản dựng
Nix/từ mã nguồn được hỗ trợ.

Để làm máy chủ trên KDE, hãy kiểm tra [yêu cầu về trình tổng hợp và đầu vào](../LINUX_PACKAGES.md#first-connection-and-hosting)
trước khi bắt đầu chia sẻ.

</details>

<details>
<summary><strong>Fedora 44 KDE</strong> — tải, cài đặt, cập nhật và gỡ bỏ</summary>

Tải [deskport-2.9.8.x86_64.rpm](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8.x86_64.rpm),
rồi mở terminal trong thư mục tải xuống:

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

DNF giải quyết phụ thuộc từ các kho Fedora đang bật. Những lần sau, mở DeskPort từ menu ứng dụng. Nâng cấp bằng
cách tải và xác minh gói RPM tương thích tiếp theo rồi cài bằng `sudo dnf install ./NEW_FILENAME.rpm`. Gỡ bằng
`sudo dnf remove deskport`. Cách này dành cho Fedora thông thường; với Bazzite hãy dùng hướng dẫn AppImage.
Để làm máy chủ trên KDE, hãy kiểm tra thêm [yêu cầu về trình tổng hợp và đầu vào](../LINUX_PACKAGES.md#first-connection-and-hosting).

</details>

<details>
<summary><strong>Arch Linux KDE</strong> — tải, cài đặt, cập nhật và gỡ bỏ</summary>

Cập nhật toàn bộ hệ thống Arch như thường lệ, rồi tải
[deskport-2.9.8-x86_64.pkg.tar.zst](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8-x86_64.pkg.tar.zst).
Mở terminal trong thư mục tải xuống:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8-x86_64.pkg.tar.zst" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo pacman -U ./deskport-2.9.8-x86_64.pkg.tar.zst &&
deskport
```

`pacman -U` cài gói cục bộ và giải quyết phụ thuộc từ các kho đã cấu hình. Những lần sau, mở DeskPort từ menu ứng
dụng. Cài các gói tải về sau bằng `sudo pacman -U ./NEW_FILENAME.pkg.tar.zst` sau khi xác minh mã kiểm tra. Gỡ bằng
`sudo pacman -R deskport`. Bản tải này không thêm DeskPort vào kho chính thức hay AUR.
Để làm máy chủ trên KDE, hãy kiểm tra thêm [yêu cầu về trình tổng hợp và đầu vào](../LINUX_PACKAGES.md#first-connection-and-hosting).

</details>

<details>
<summary><strong>Bazzite KDE</strong> — AppImage, khởi động và gỡ bỏ</summary>

Tải
[DeskPort-2.9.8-x86_64.AppImage](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-x86_64.AppImage).
Dừng chia sẻ và dùng **Quit** để thoát hoàn toàn mọi phiên bản DeskPort cũ; đóng cửa sổ có thể khiến nó vẫn chạy.
Lưu AppImage mới vào vị trí cố định trước khi bật khởi động khi đăng nhập:

```sh
mkdir -p "$HOME/Applications/DeskPort" &&
cd "$HOME/Applications/DeskPort" &&
curl --fail --location --output DeskPort-2.9.8-x86_64.AppImage https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-x86_64.AppImage &&
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "DeskPort-2.9.8-x86_64.AppImage" { print }' SHA256SUMS.txt | sha256sum --check - &&
chmod +x DeskPort-2.9.8-x86_64.AppImage &&
./DeskPort-2.9.8-x86_64.AppImage
```

Mở như bình thường; không cần xóa hay di chuyển các thư viện đi kèm. Nếu khởi động khi đăng nhập trỏ tới AppImage cũ,
hãy mở tệp mới tại đường dẫn cuối cùng và làm mới khởi động khi đăng nhập. Để dùng AppImage trên một bản phân phối
x86_64 khác trong danh sách, hãy làm theo các bước này thay vì cài gói gốc.

[Hướng dẫn AppImage](https://docs.bazzite.gg/Installing_and_Managing_Software/AppImage/) của Bazzite mô tả Gear
Lever để tích hợp vào menu ứng dụng. Nếu công cụ tích hợp di chuyển tệp, hãy làm mới khởi động DeskPort từ vị trí
cuối cùng sau đó. Nâng cấp cần tải và xác minh AppImage mới. Để gỡ bỏ, tắt khởi động DeskPort khi đăng nhập, thoát
DeskPort, xóa tệp và xóa mục menu bằng công cụ tích hợp đã tạo ra nó. Chạy AppImage trên máy chủ Bazzite để chia sẻ
màn hình; cài trong Distrobox không tạo tích hợp với màn hình của máy chủ. Flatpak bên dưới chỉ hỗ trợ xem.

</details>

<details>
<summary><strong>Omarchy / Hyprland</strong> — gói Arch cục bộ và yêu cầu làm máy chủ</summary>

Cập nhật hệ thống Omarchy như thường lệ, rồi tải
[deskport-2.9.8-x86_64.pkg.tar.zst](https://github.com/keithxc/deskport/releases/download/v2.9.8/deskport-2.9.8-x86_64.pkg.tar.zst).
Mở terminal trong thư mục tải xuống:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "deskport-2.9.8-x86_64.pkg.tar.zst" { print }' SHA256SUMS.txt | sha256sum --check - &&
sudo pacman -U ./deskport-2.9.8-x86_64.pkg.tar.zst &&
deskport
```

Những lần sau, dùng trình khởi chạy ứng dụng. Nâng cấp bằng cách tải và xác minh gói Arch cục bộ tiếp theo rồi cài
bằng `sudo pacman -U ./NEW_FILENAME.pkg.tar.zst`. Gỡ bằng `sudo pacman -R deskport`. Menu gói kho/AUR của Omarchy
không biến bản tải từ GitHub này thành gói trong kho.

Làm máy chủ trên Hyprland dùng một đầu ra không màn hình chuyên dụng. Mã nguồn 0.7.3 hỗ trợ chính sách nhân bản,
tắt các màn hình khác và mở rộng khi có thể khôi phục an toàn danh tính màn hình và trạng thái môi trường chạy; xem
[cho thuê màn hình Hyprland](../HYPRLAND_DISPLAY.md). Làm theo [hướng dẫn máy chủ Omarchy/Hyprland](../CLI.md#omarchy-and-hyprland)
về yêu cầu trình tổng hợp đang chạy, quyền chụp màn hình và dịch vụ SSH. Kiểm tra phiên bản Hyprland đã cài trước khi
áp dụng cú pháp quyền. Chỉ cài gói không cấu hình đăng nhập không cần giám sát và không xác minh luồng hoạt động.

</details>

<details>
<summary><strong>Phương án Flatpak</strong> — chỉ xem, trên hệ thống đã cấu hình Flatpak</summary>

Tải [DeskPort-2.9.8-client-x86_64.flatpak](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-client-x86_64.flatpak),
rồi mở terminal trong thư mục tải xuống:

```sh
curl --fail --location --output SHA256SUMS.txt https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt &&
awk '$2 == "DeskPort-2.9.8-client-x86_64.flatpak" { print }' SHA256SUMS.txt | sha256sum --check - &&
flatpak install --user --reinstall ./DeskPort-2.9.8-client-x86_64.flatpak &&
flatpak run io.github.keithxc.DeskPort
```

Gói cục bộ có thể tải môi trường chạy Freedesktop Platform 25.08. Gói này chỉ hỗ trợ xem, không có máy chủ DeskPort
hay tích hợp dịch vụ đăng nhập. Cài các gói tải về sau bằng `flatpak install --user --or-update ./NEW_FILENAME.flatpak`
sau khi xác minh mã kiểm tra. Gỡ bằng `flatpak uninstall --user io.github.keithxc.DeskPort`. Đây là gói từ bản phát hành
trên GitHub; việc cài đặt không cần DeskPort có mặt trên Flathub.

</details>

Để làm máy chủ, hãy dùng phiên đồ họa đã đăng nhập bình thường và cấu hình
[điều kiện chụp màn hình và đầu vào](../LINUX_PACKAGES.md#first-connection-and-hosting). Thử chia sẻ với một thiết
bị khách trên LAN hoặc VPN dự định trước khi bật khởi động khi đăng nhập tùy chọn. Cài gói không cấu hình khả năng kết
nối mạng hay cấp quyền đầu vào cho máy chủ. Dừng chia sẻ và thoát DeskPort trước khi gỡ gói; tắt khởi động khi đăng nhập
nếu đã bật. Gỡ gói vẫn giữ cài đặt DeskPort trong thư mục home của bạn.

### Tình trạng trong kho Linux

| Kênh | Trạng thái | Cài đặt |
| --- | --- | --- |
| Gói phát hành trên GitHub | 2.9.8 ổn định | Tải gói cho bản phân phối của bạn ở trên |
| Nix flake của dự án | 2.9.8 ổn định | `nix run --refresh github:keithxc/deskport/v2.9.8` |
| AUR `deskport-bin` | Công thức đã thử; việc phát hành bị chặn do tạm ngừng đăng ký tài khoản mới | [Tự dựng công thức trên máy](../LINUX_PACKAGES.md#arch-linux-and-aur) |
| Nixpkgs `deskport` | Đã gửi [PR #572043](https://github.com/NixOS/nixpkgs/pull/572043) để xem xét; chưa hợp nhất | Dùng flake của dự án cho đến khi được đưa vào |
| Kho chính thức Arch / Flathub | Chưa có | Dùng tệp từ bản phát hành; Flatpak chỉ để xem |

Gói Arch tải về được cài bằng `pacman -U`; gói này không giúp dùng được `pacman -S deskport`. Tương tự, flake của dự
án không làm cho `pkgs.deskport` có trong Nixpkgs. Đầu vào máy chủ, quyền chụp màn hình và cấu hình tường lửa tách
biệt với việc cài ứng dụng; xem [hướng dẫn cài đặt Linux](../LINUX_PACKAGES.md#nixos-and-nix).

## So sánh với sản phẩm tương tự

Đây là bảng so sánh quy trình làm việc và nền tảng được đối chiếu với tài liệu chính thức vào ngày **2026-12-31**, không phải bài đo độ trễ hay chất lượng hình ảnh. Tính năng và giới hạn có thể thay đổi.

| Tiêu chí | DeskPort | Moonlight + Sunshine | Apollo (nhánh Sunshine) | Parsec | RustDesk |
| --- | --- | --- | --- | --- | --- |
| Quy trình chính | Không gian làm việc bền bỉ, ẩn và gọi lại một phím, tự khớp kích thước và bàn giao an toàn | Stream game và màn hình độ trễ thấp qua hai ứng dụng client/host riêng | Stream từ Windows kèm màn hình ảo riêng từng thiết bị (Moonlight/Artemis) | Remote desktop tương tác và cộng tác nhóm | Điều khiển từ xa tổng quát và hỗ trợ IT |
| Máy chủ desktop | macOS Apple Silicon, Linux x86_64, Windows x64 & ARM64 (chung một app; Flatpak chỉ xem) | Windows, macOS, Linux và FreeBSD tùy giới hạn từng hệ điều hành | Chỉ Windows (host) | Windows và macOS; Linux không thể làm host | Windows, macOS và Linux |
| Màn hình ảo & tự động co giãn | Tích hợp sẵn trên macOS (5K Quartz), Linux Wayland (KWin/Mutter/Hyprland) & Windows VDD; tự khôi phục bố cục | Cần tự cài driver bên thứ ba, script hoặc đầu cắm HDMI giả theo từng OS | Driver màn hình ảo tích hợp sẵn cho Windows theo từng client | Màn hình ảo Windows/macOS (nhiều màn hình ảo ở gói trả phí) | Tùy chọn màn hình vật lý/riêng tư cơ bản, không có luồng màn hình ảo thống nhất |
| Trình duyệt / terminal không cài đặt | Trình duyệt HTTPS WebRTC tích hợp (:48992) + Terminal TUI (Kitty/Sixel/24-bit qua connect.sh / connect.ps1) | Cần cài ứng dụng Moonlight | Cần ứng dụng Moonlight hoặc Artemis | Trình duyệt Chromium được hỗ trợ (cần tài khoản) | Tùy chọn web client tự host hoặc gói Pro |
| Ứng dụng di động | iPhone/iPad gốc (App Store) & Android APK hỗ trợ chạm/trackpad + bàn phím PC | iOS/iPadOS và Android (Moonlight) | Android (Artemis) & client Moonlight | Chỉ Android; không có ứng dụng iOS/iPadOS | iOS/iPadOS và Android (iOS chỉ xem) |
| Cài đặt & ghép nối | Cài một app duy nhất cho cả xem và chia sẻ; duyệt thiết bị tại chỗ và xác nhận tiếp quản | Cài và cấu hình Sunshine riêng rồi ghép nối Moonlight bằng PIN | Cài Apollo trên Windows rồi ghép nối Artemis/Moonlight | Tài khoản đám mây Parsec và ứng dụng | Máy chủ ID/relay công cộng hoặc tự dựng hbbs/hbbr |
| Mạng & quyền riêng tư | LAN trực tiếp hoặc VPN riêng (Tailscale/WireGuard); không tài khoản đám mây hay relay | Tự host; dùng LAN/VPN riêng | Tự host; dùng LAN/VPN riêng | Tài khoản Parsec và hạ tầng tín hiệu đám mây | Relay công cộng hoặc máy chủ OSS/Pro tự host |
| Mã nguồn & giấy phép | Miễn phí GPL-3.0 (+ No Claude cho mã gốc) bản desktop/TUI/Web; app di động trả phí riêng | Client và host mã nguồn mở | Host mã nguồn mở (GPL-3.0) | Phần mềm độc quyền và dịch vụ thương mại | Client và máy chủ OSS mở; có gói Pro thương mại |

<!-- deskport-seo-cmp-link -->
Xem so sánh đầy đủ và câu hỏi thường gặp trên trang web: [DeskPort so với Moonlight + Sunshine, Apollo, Parsec & RustDesk](https://keithxc.github.io/deskport/vi/vs-moonlight-sunshine.html).

Nguồn: [Moonlight](https://moonlight-stream.org/),
[cài đặt và nền tảng hỗ trợ của Sunshine](https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html), [Apollo](https://github.com/ClassicOldSong/Apollo),
[ứng dụng khách RustDesk](https://rustdesk.com/docs/en/client/),
[tự lưu trữ RustDesk](https://rustdesk.com/docs/en/self-host/),
[khả năng tương thích nền tảng Parsec](https://support.parsec.app/hc/en-us/articles/32381568346644-Hardware-and-Software-Compatibility),
[thiết lập Parsec trên Linux](https://support.parsec.app/hc/en-us/articles/32381552552340-Install-Parsec-App-on-Linux).
Giới hạn nền tảng hiện tại của DeskPort được liệt kê ở trên; bảng này không ngụ ý tính năng ngang bằng trên mọi hệ
điều hành hay lợi thế hiệu năng đã đo.

Xem [ghi chú phát hành 2.9.8](../releases/RELEASE_2.9.8.md), [kiến trúc](../ARCHITECTURE.md) và [lộ trình](../ROADMAP.md).

## Dựng và chạy trên Linux

Khi đã bật Nix và flakes:

```sh
git clone https://github.com/keithxc/deskport.git
cd deskport
nix build
./result/bin/deskport
```

Các phụ thuộc mã nguồn bên thứ ba của trình xem được đưa vào kho; lõi dùng chung và đầu vào dựng Nix vẫn là phụ
thuộc bên ngoài được ghim phiên bản. Bản dựng gốc phải khởi tạo `shared/deskport-core`. Xem [docs/VENDORED.md](../VENDORED.md).
Về thiết lập SSH, quản lý máy chủ cục bộ, điều kiện VPS và Omarchy/Hyprland, xem [hướng dẫn CLI](../CLI.md).
`deskport doctor` kiểm tra điều kiện làm máy chủ; `deskport status --json` kiểm tra phiên bản đang chạy mà không mở
cửa sổ. `nix run . -- --help`

Để có bản dựng gốc có thể chỉnh sửa:

```sh
git submodule update --init shared/deskport-core
nix develop
mkdir -p build
cd build
qmake ../moonlight-qt.pro CONFIG+=disable-prebuilts
make -j4
./app/deskport
```

Tên tệp của dự án gốc được giữ nguyên để bản fork dễ xem xét.

## Khác gì so với Moonlight?

- Máy chủ Sunshine tích hợp với phê duyệt thiết bị, tiếp quản và cài đặt theo thiết bị.
- Phiên vẫn kết nối khi trình xem bị ẩn; gọi lại từ khay/thanh menu.
- Truy cập qua trình duyệt bằng HTTPS do máy chủ cung cấp.
- Tệp thực thi `deskport` riêng, không gian cài đặt Qt `DeskPort` và
  ID ứng dụng Linux `io.github.keithxc.DeskPort`.
- Mặc định truyền phát trong cửa sổ và điều khiển con trỏ tuyệt đối.
- Tắt tiếng khi mất tiêu điểm; mặc định tắt tối ưu game, chuột bằng tay cầm, chế độ nhiều tay cầm,
  đầu vào tay cầm nền và trạng thái Discord.
- Không có lời nhắc cập nhật Moonlight gốc cho ứng dụng độc lập này.
- Môi trường Nix được khóa và quy trình dựng Linux.

Giao diện máy tính có các trang thiết bị, chia sẻ và cài đặt, với lựa chọn ngôn ngữ và quyền máy chủ riêng. Đóng trình
xem vẫn giữ phiên và mở danh sách thiết bị. Thiết bị đang hoạt động có nút Quay lại màn hình; các thiết bị khác hiển thị
chi tiết cho đến khi phiên hiện tại bị ngắt. Ghim thiết bị hay dùng và chọn danh sách gọn hoặc thẻ. Giao diện theo hệ
thống, có thể ép chế độ sáng hoặc tối.

## Phạm vi nền tảng

Xem [bảng nền tảng](#nền-tảng-được-hỗ-trợ) ở trên để biết trạng thái phát hành của từng nền tảng. Bản máy tính hỗ trợ macOS
Apple Silicon, Linux x86_64 và Windows x64 ở cả vai trò trình xem lẫn máy chủ; ứng dụng di động chỉ là thiết bị khách.

Hỗ trợ thiết bị khách và máy chủ là riêng biệt: máy chủ Mac không cần ứng dụng DeskPort cho Mac. Giải mã phần cứng,
đầu vào trực tiếp, chất lượng hình ảnh và độ trễ gọi lại cần kiểm thử trong phiên thật; bản dựng thành công không
chứng minh được những điều đó.

## Cột mốc tiếp theo

Giữ một phiên kết nối qua **50 chu kỳ ẩn/hiện**, hiển thị cửa sổ trên không gian làm việc hiện tại và trả lại đầu vào
cục bộ một cách tin cậy. Đo độ trễ khung hình mới và mức dùng tài nguyên nền tách biệt với việc cửa sổ xuất hiện.

Xem [lộ trình](../ROADMAP.md) để biết tiêu chí nghiệm thu và tính năng hoãn lại, và [ghi chú dự án gốc](../UPSTREAM.md)
về nguồn gốc và ranh giới bảo trì.

## Xác minh

```sh
nix build
python3 scripts/deskport-smoke.py ./result
```

Kiểm thử khói dùng thư mục cấu hình/bộ nhớ đệm XDG tạm thời và nền tảng Qt ngoài màn hình. Nó không ghép nối với máy
chủ, không bắt đầu truyền phát và không gửi đầu vào.

## Điều khiển hằng ngày

Đóng cửa sổ vẫn để DeskPort chạy trong khay/thanh menu. Dùng **Open DeskPort** để gọi lại, **Disconnect viewer** để
chỉ kết thúc kết nối hiện tại, hoặc **Quit DeskPort** để thoát dịch vụ. Chia sẻ cục bộ vẫn tiếp tục khi trình xem đóng.

Chia sẻ bảng tạm văn bản thuần và bắt phím tắt hệ thống được bật mặc định trên cả hai thiết bị đã liên kết. Thay đổi
cài đặt áp dụng sau khi kết nối lại. Chỉ các lần sao chép mới được chia sẻ, tối đa 1 MiB. Hình ảnh và tệp được hỗ trợ
được lấy theo yêu cầu giữa các máy tính tương thích đã đồng ý tham gia; xem [giới hạn](../CLIPBOARD.md). Ở chế độ con
trỏ máy tính, bàn phím được định tuyến theo con trỏ bên trong video đang được chọn.
**Ctrl+Alt+Shift+Z** nhả đầu vào;
**Ctrl+Alt+Shift+Q** ngắt trình xem. Nhấp vào bên trong để lấy lại đầu vào sau khi nhả rõ ràng. Phím tắt do hệ điều hành
giữ lại phụ thuộc vào trình tổng hợp.

Khởi động khi đăng nhập và khôi phục cần phiên đăng nhập đồ họa đang hoạt động. Xem
[kiểm tra nghiệm thu và giới hạn](../INPUT_SERVICE_ACCEPTANCE.md) trước khi dựa vào một máy tính để truy cập không giám sát.

## Giấy phép và ghi công

DeskPort là phái sinh độc lập của [Moonlight Qt](https://github.com/moonlight-stream/moonlight-qt), ban đầu dựa trên
v6.1.0. Đây không phải bản phát hành chính thức của Moonlight hay Sunshine. Moonlight cung cấp nền tảng truyền phát;
[Sunshine](https://github.com/LizardByte/Sunshine) được tích hợp trong gói máy chủ macOS, Windows và Linux (trừ Flatpak
chỉ để xem) và được cung cấp qua gói Nix trên Linux. Các dịch vụ Sunshine cài riêng vẫn độc lập.

GPL-3.0-or-later; xem [LICENSE](../../LICENSE), các thông báo mã nguồn được giữ lại và giấy phép của từng phụ thuộc đi kèm
trong [docs/VENDORED.md](../VENDORED.md). Tài liệu gốc được lưu trong [README.upstream.md](README.upstream.md).

### Chẩn đoán và phản hồi

Nhật ký chẩn đoán được bật mặc định. Tái hiện sự cố, rồi tạo tệp ZIP nhật ký và mở bản nháp issue trên GitHub. Hãy xem
lại ZIP trước khi đính kèm: issue trên GitHub là công khai, và DeskPort không tải lên hay gửi bất cứ thứ gì thay bạn.
Xem [dữ liệu chẩn đoán và giới hạn](../DIAGNOSTICS.md).
