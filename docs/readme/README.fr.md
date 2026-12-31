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
  <b>Français</b><br>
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
  <a href="README.vi.md">Tiếng Việt</a> ·
  <a href="README.bo.md">བོད་ཡིག</a>
</p>

> **[2.9.8 stable](https://github.com/keithxc/deskport/releases/tag/v2.9.8)** · [2.9.8](../releases/RELEASE_2.9.8.md)
>
> Associez un client DeskPort à un hôte DeskPort. L’association d’appareils DeskPort est incompatible avec la version d’origine de Sunshine côté hôte et celle de Moonlight côté client. Les paquets hôte complets incluent la version de Sunshine adaptée à DeskPort.

<p align="center">
  Un espace de travail de bureau à distance indépendant, avec son propre client et son propre hôte.<br>
  Gardez votre bureau distant prêt en arrière-plan, amenez-le sur votre espace de travail
  actuel en une action, et rangez-le sans vous reconnecter.
</p>

<p align="center">
  <a href="https://github.com/keithxc/deskport/releases/tag/v2.9.8"><img alt="Desktop release" src="https://img.shields.io/badge/desktop-2.9.8-71e0c3"></a>
  <a href="https://apps.apple.com/us/app/deskport/id6812389978"><img alt="App Store" src="https://img.shields.io/badge/App%20Store-iPhone%20%26%20iPad%20%C2%B7%20%244.99-0a84ff?logo=apple&logoColor=white"></a>
  <a href="https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk"><img alt="Android 2.9.8 APK" src="https://img.shields.io/badge/Android-2.9.8%20APK-206d3a?logo=android&amp;logoColor=white"></a> <del>$4.99</del>
  <a href="../../LICENSE"><img alt="License" src="https://img.shields.io/badge/license-GPL--3.0--or--later-blue"></a>
</p>

<!-- deskport-seo-links-start -->
<p align="center">
  <strong>Site web & guides:</strong>
  <a href="https://keithxc.github.io/deskport/fr/">Site officiel</a> ·
  <a href="https://keithxc.github.io/deskport/fr/vs-moonlight-sunshine.html">vs Moonlight + Sunshine / Apollo / Parsec / RustDesk</a> ·
  <a href="https://keithxc.github.io/deskport/fr/virtual-display.html">Guide écrans virtuels (macOS 5K / Linux Wayland / Windows)</a> ·
  <a href="https://keithxc.github.io/deskport/fr/terminal-browser.html">Terminal TUI sans installation & accès navigateur</a>
</p>
<!-- deskport-seo-links-end -->

---

## Fonctionnalités principales

- **Une seule application de bureau pour afficher et partager.** Sunshine intégré, approbation des appareils,
  identifiants et réglages indépendants ; aucune installation séparée de Sunshine pour les
  paquets hôtes macOS, Windows et Linux (hors Flatpak, limité à l'affichage).
- **Un espace de travail qui suit votre client.** Dimensionnement adaptatif sur les hôtes macOS
  et KDE compatibles, HiDPI, dispositions mobiles portrait/paysage et réglage de taille par appareil.
  Les changements de taille reconnectent brièvement la vidéo ; ce ne sont pas des changements d'encodeur transparents.
- **Choisissez la politique d'affichage de l'hôte.** Écran principal virtuel avec écrans en miroir,
  écran principal virtuel avec les autres écrans désactivés, ou espace de travail étendu sur les hôtes
  compatibles. DeskPort restaure la disposition enregistrée à la fin de la session.
- **Passez d'un appareil autorisé à l'autre.** Confirmez avant de reprendre une session
  active ; le client évincé reçoit une explication authentifiée de la reprise.
- **Gardez le travail de bureau à portée de main.** Masquez et rappelez un visualiseur connecté, libérez
  l'entrée distante lorsqu'il est masqué, et déconnectez l'affichage indépendamment du partage local.
- **Enregistrez les réglages par ordinateur.** Image, audio, entrée, réglage du bureau et modification
  d'adresse restent liés à l'appareil ; cartes, épinglage, thèmes et interfaces localisées.
- **Partagez le presse-papiers du bureau à la demande.** Le texte est mis à jour immédiatement ;
  les images et fichiers pris en charge sont récupérés sur demande, entre pairs de bureau liés
  ayant activé l'option. Voir [portée et limites du presse-papiers](../CLIPBOARD.md).
- **Contrôles mobiles natifs.** iPhone/iPad et le client Android offrent
  la saisie tactile/trackpad, des contrôles clavier et un accès direct au bureau distant.
- **Démarrage à l'ouverture de session et récupération macOS, en option.** Ils nécessitent une session graphique
  active et l'approbation du système ; ils ne déverrouillent pas FileVault et n'ouvrent pas de session à votre place.

## Aperçu de l'interface

Captures d'écran de l'interface actuelle avec des appareils de démonstration synthétiques. Cliquez sur un panneau
pour afficher l'image en taille réelle ; ces aperçus n'impliquent aucune disponibilité en boutique ou en version publiée.

| Appareils et groupes | Réglages d'écran par appareil | Manuel intégré |
| --- | --- | --- |
| [![Appareils et groupes](../media/devices.png)](../media/devices.png) | [![Réglages d'écran par appareil](../media/device-settings.png)](../media/device-settings.png) | [![Manuel intégré](../media/manual.png)](../media/manual.png) |

## Plateformes prises en charge

Les paquets exacts 2.9.0 pour macOS ont passé les contrôles Developer ID, notarisation Apple et Gatekeeper après extraction du ZIP. Sous Windows, les contrôles de mise à niveau par Setup, démarrage, service/serverinfo et analyse Defender ont réussi. Les vérifications Linux couvrent les paquets, VM, conteneurs et démarrage. Ces résultats ne valident pas intégralement le streaming sur matériel physique, l'entrée, les transitions d'affichage, le HDR ou le presse-papiers.

[VERIFICATION.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION.txt) · [VERIFICATION-linux.txt](https://github.com/keithxc/deskport/releases/download/v2.9.0/VERIFICATION-linux.txt) · [PC_SUPPORT_MATRIX](../PC_SUPPORT_MATRIX.md)

| Plateforme | Rôle | État de la version | Téléchargement |
| --- | --- | --- | --- |
| macOS Apple Silicon, macOS 26+ | Visualiseur + hôte + écran virtuel natif | **2.9.8 stable** ; signature Developer ID et notarisation Apple requises | [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg) · Homebrew: `brew install --cask keithxc/tap/deskport` |
| Linux x86_64 | Visualiseur + hôte ; espace de travail virtuel adaptatif sur les hôtes KWin, Mutter et Hyprland compatibles | **2.9.8 stable** : DEB, RPM, Arch, AppImage, archive portable et Nix | [Version](https://github.com/keithxc/deskport/releases/tag/v2.9.8) · [guide d'installation](../LINUX_PACKAGES.md) |
| Linux x86_64 Flatpak | Visualiseur uniquement | **2.9.8 stable**, Freedesktop Platform 25.08 | [Version](https://github.com/keithxc/deskport/releases/tag/v2.9.8) |
| iPhone / iPad, iOS/iPadOS 15+ | Client uniquement | App Store ; les builds plus récents sont testés séparément dans TestFlight | [App Store](https://apps.apple.com/us/app/deskport/id6812389978) |
| Android 8.0+ | Client uniquement | **2.9.8 (76)** · Test fermé Google Play en cours | [Télécharger l’APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) |
| Windows x64 | Visualiseur + hôte + écran virtuel | **2.9.8 stable** ; Setup avec hôte, ZIP portable réservé à la visualisation ; application et installateur non signés | [Installateur](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-setup-full.exe) · [ZIP](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-windows-x64-portable-full.zip) |
| Linux ARM64 / Mac Intel | Non qualifié | Aucun paquet de version vérifié | — |

> **Avertissement antivirus Windows :** Un antivirus peut signaler à tort les composants auxiliaires Windows de DeskPort (faux positif).
> Nous ne l'avons pas constaté lors de nos propres tests. Gardez Defender activé ; si un avertissement apparaît,
> consultez le rapport de vérification de la version et l'[historique des échantillons](../WINDOWS_DEVELOPMENT.md#windows-antivirus-notice).

Les paquets Linux natifs nécessitent glibc 2.39+ : Ubuntu 24.04+/Debian 13+, Fedora 44,
Arch actuel. L'AppImage embarque un runtime privé pour les bureaux avec une glibc plus ancienne ;
les pilotes matériels et la prise en charge du compositeur déterminent toujours les capacités d'hôte. L'hébergement avec écran virtuel sous KDE nécessite
des entrées d'autorisation du compositeur. Les paquets natifs/Nix fournissent des entrées fixes ; les builds
AppImage et portables enregistrent automatiquement le chemin actuel du helper d'affichage
au démarrage du partage. L'entrée sur l'hôte nécessite toujours des autorisations sur les périphériques. Les applications mobiles
n'hébergent pas de bureaux.
Une définition de source ou une compilation réussie ne constitue pas à elle seule une plateforme prise en charge.

## Installation

**macOS :** Installez via Homebrew Cask (`brew install --cask keithxc/tap/deskport`, incluant le CLI `deskport`) ou Ouvrez le [DMG](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-macos-arm64.dmg),
faites glisser DeskPort dans Applications et ouvrez-le. Accordez les autorisations Enregistrement de l'écran et
Accessibilité pour utiliser les fonctions d'hôte. Nix et Homebrew ne sont pas nécessaires.

**Linux :** Choisissez le [paquet 2.9.8](https://github.com/keithxc/deskport/releases/tag/v2.9.8)
adapté à votre système et suivez le [guide d'installation](../LINUX_PACKAGES.md),
y compris les autorisations d'entrée de l'hôte. Avec Nix : `nix run --refresh github:keithxc/deskport/v2.9.8`.
Flatpak permet uniquement l'affichage. Les fichiers de la version incluent des [sommes de contrôle SHA-256](https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt) et un [rapport de vérification](https://github.com/keithxc/deskport/releases/download/v2.9.8/VERIFICATION.txt).

**Android 2.9.8 (76)** · ~~$4.99~~ · En attendant la fin du test fermé sur Google Play, l’[APK](https://github.com/keithxc/deskport/releases/download/v2.9.8/DeskPort-2.9.8-76.apk) est disponible temporairement sur GitHub. Le code source des clients mobiles est privé. Seul le fichier d’installation est distribué ici.

La version 63 utilise la même clé de signature que Google Play. Une mise à jour vers une version ultérieure de Play conserve les ordinateurs associés et les réglages. Si vous avez installé la version 62 de GitHub, vous devez la désinstaller avant d’installer la 63. Les réglages locaux seront effacés et il faudra associer de nouveau vos ordinateurs.

**iPhone / iPad :** Installez [DeskPort depuis l'App Store](https://apps.apple.com/us/app/deskport/id6812389978).
L'application mobile est un achat unique payant ; consultez votre boutique pour le prix local actuel.
Les versions de bureau restent gratuites et open source. Les achats financent la signature,
le matériel de test et la poursuite du développement.

Lancez le partage sur l'hôte DeskPort, sélectionnez-le dans le client DeskPort et approuvez l'appareil sur l'hôte. Utilisez un réseau local ou votre propre VPN, comme Tailscale ; DeskPort ne fournit ni service de compte, ni bureau hébergé, ni relais, ni tunnel réseau. Les nouvelles adresses manuelles utilisent le port `48989` ; indiquez le port affiché sur la page de partage de l'hôte s'il est différent.

Historique : les changements et limites de vérification de [0.7.3](../releases/RELEASE_0.7.3.md) et le remplacement [0.7.4](../releases/RELEASE_0.7.4.md) restent documentés dans leurs notes d'origine ; ce ne sont pas des résultats de validation de 2.9.8.

<details>
<summary>0.7.3 / 0.7.2</summary>

**0.7.3 stable :** Cette version apporte un catalogue d’interface partagé en 22 langues avec changement de langue dans le navigateur et améliore le partage dans les sessions Windows ouvertes et le DPI des écrans virtuels, le runtime Linux et le presse-papiers Wayland, les espaces de travail Hyprland/X11 sécurisés, l’IME local optionnel et les cartes carrées des appareils. Les changements et limites de vérification figurent dans les [notes de version 0.7.3](../releases/RELEASE_0.7.3.md).

**Périmètre de vérification de 0.7.3 :** Sous Windows, la comparaison exacte du contenu, les contrôles PE et CLI native ainsi que l’analyse Defender sans détection ont réussi ; l’installation, la connexion graphique et le streaming n’ont pas été testés. L’AppImage final a passé les contrôles dans une VM Bazzite avec FUSE normal et GPU logiciel. Dans la VM Ubuntu 26.04, le DEB de 0.7.2 reproduisait le plantage VA ; le DEB final de 0.7.3 le corrige et a passé la mise à niveau. Le retour à la version précédente a reproduit son plantage ; la désinstallation qui a suivi a conservé la configuration synthétique de test. La capture et la récupération GNOME restent non validées. Les résultats des conteneurs/Flatpak et les autres limites figurent dans le [rapport de vérification](https://github.com/keithxc/deskport/releases/download/v0.7.3/VERIFICATION.txt) ; cela ne constitue pas une validation complète sur matériel physique.

</details>

**Historique : 0.7.2 stable :** La [version de bureau](https://github.com/keithxc/deskport/releases/tag/v0.7.2) regroupe des améliorations du redimensionnement, du streaming à distance, de l’économiseur de données et du runtime Linux, et corrige des problèmes de l’AppImage sous Bazzite/KDE Wayland. Voir les [notes de version 0.7.2](../releases/RELEASE_0.7.2.md) ; les étapes d’installation par distribution Linux figurent dans le [README anglais](../../README.md#linux-installation-by-distribution).

**Accès par navigateur :** Les hôtes de bureau servent un bureau distant HTTPS avec un
code de connexion de 30 secondes, un appairage facultatif du navigateur pendant sept jours, un dimensionnement adaptatif
et le plein écran. Voir les [notes de version 0.7.1](../releases/RELEASE_0.7.1.md) et le
[guide du navigateur](../BROWSER_ACCESS.md). L'AppImage inclut un runtime glibc privé ;
les paquets natifs conservent leur exigence de glibc 2.39.

### Disponibilité dans les dépôts Linux

Pour installer ou mettre à niveau 2.9.8, suivez le [guide Linux](../LINUX_PACKAGES.md) et les [étapes par distribution du README anglais](../../README.md#linux-installation-by-distribution). Quittez complètement l'ancienne application avant la mise à niveau et vérifiez le paquet avec [SHA256SUMS.txt](https://github.com/keithxc/deskport/releases/download/v2.9.8/SHA256SUMS.txt). Flatpak permet uniquement la visualisation.

| Canal | État | Installation |
| --- | --- | --- |
| Paquets de version GitHub | 2.9.8 stable | Téléchargez ci-dessus le paquet de votre distribution |
| Flake Nix upstream | 2.9.8 stable | `nix run --refresh github:keithxc/deskport/v2.9.8` |
| AUR `deskport-bin` | Recette testée ; publication bloquée par la suspension des inscriptions de nouveaux comptes | [Compiler la recette localement](../LINUX_PACKAGES.md#arch-linux-and-aur) |
| Nixpkgs `deskport` | [PR #572043](https://github.com/NixOS/nixpkgs/pull/572043) soumise pour revue ; non fusionnée | Utilisez le flake upstream jusqu'à l'intégration |
| Dépôts officiels Arch / Flathub | Non référencé | Utilisez les téléchargements de version ; Flatpak est limité à l'affichage |

Le paquet Arch téléchargeable s'installe avec `pacman -U` ; il ne rend pas
`pacman -S deskport` disponible. De même, le flake upstream ne rend pas
`pkgs.deskport` disponible dans Nixpkgs. L'entrée de l'hôte, les autorisations de capture et la configuration
du pare-feu sont distinctes de l'installation de l'application ; voir le
[guide d'installation Linux](../LINUX_PACKAGES.md#nixos-and-nix).

## Comparaison avec des produits similaires

Ceci est une comparaison de flux de travail et de plateformes vérifiée d'après la documentation officielle le **2026-12-31**, et non un benchmark de latence ou de qualité d'image. Les fonctionnalités et limites peuvent évoluer.

| Critère | DeskPort | Moonlight + Sunshine | Apollo (fork Sunshine) | Parsec | RustDesk |
| --- | --- | --- | --- | --- | --- |
| Usage principal | Espace de bureau persistant, masquer/rappeler en une touche, taille adaptative et reprise sécurisée | Streaming jeu/bureau basse latence via client et hôte séparés | Streaming Windows avec écrans virtuels par client (Moonlight/Artemis) | Bureau à distance interactif et collaboration d'équipe | Contrôle à distance généraliste et support informatique |
| Hôtes desktop | macOS Apple Silicon, Linux x86_64, Windows x64 & ARM64 (une seule app ; Flatpak lecteur seul) | Windows, macOS, Linux et FreeBSD selon limites OS | Windows uniquement (hôte) | Windows et macOS ; Linux ne peut pas héberger | Windows, macOS et Linux |
| Écran virtuel & mise à l'échelle | Intégré sur macOS (5K Quartz), Linux Wayland (KWin/Mutter/Hyprland) & Windows VDD ; restaure les écrans | Nécessite pilotes tiers, scripts ou prises HDMI fictives selon l'OS | Pilote d'écran virtuel Windows intégré par client | Écrans virtuels Windows/macOS (multi-écrans sur offres payantes) | Options physiques/confidentialité de base sans flux virtuel unifié |
| Navigateur / terminal sans installation | Navigateur HTTPS WebRTC intégré (:48992) + Terminal TUI (Kitty/Sixel/24-bit via connect.sh / connect.ps1) | Installation d'une app Moonlight requise | Client Moonlight ou Artemis requis | Client web Chromium compatible (compte requis) | Client web optionnel auto-hébergé ou Pro |
| Clients mobiles | iPhone/iPad natif (App Store) & APK Android avec tactile/trackpad + clavier PC | iOS/iPadOS et Android (Moonlight) | Android (Artemis) & clients Moonlight | Android seul ; aucun client iOS/iPadOS | iOS/iPadOS et Android (iOS lecteur seul) |
| Installation & appairage | Une seule installation desktop (client + hôte) ; approbation locale et confirmation de reprise | Installer et configurer Sunshine séparément puis appairer Moonlight par PIN | Installer Apollo sur Windows puis appairer Artemis/Moonlight | Compte cloud Parsec et application | Serveurs ID/relais publics ou serveur auto-hébergé hbbs/hbbr |
| Réseau & vie privée | LAN direct ou votre propre VPN (Tailscale/WireGuard) ; zéro compte cloud ni relais | Auto-hébergé ; votre propre LAN/VPN | Auto-hébergé ; votre propre LAN/VPN | Compte Parsec et infrastructure de signalisation cloud | Relais public ou serveur auto-hébergé OSS/Pro |
| Code source & licence | Desktop/TUI/Web gratuit GPL-3.0 (+ No Claude sur le code original) ; apps mobiles payantes séparées | Clients et hôte open source | Hôte open source (GPL-3.0) | Logiciel propriétaire et service commercial | Client et serveur OSS ouverts ; offre Pro commerciale |

<!-- deskport-seo-cmp-link -->
Comparatif complet et FAQ sur le site : [DeskPort vs Moonlight + Sunshine, Apollo, Parsec & RustDesk](https://keithxc.github.io/deskport/fr/vs-moonlight-sunshine.html).

Sources : [Moonlight](https://moonlight-stream.org/),
[Sunshine installation and platform support](https://docs.lizardbyte.dev/projects/sunshine/latest/md_docs_2getting__started.html), [Apollo](https://github.com/ClassicOldSong/Apollo),
[RustDesk clients](https://rustdesk.com/docs/en/client/),
[RustDesk self-hosting](https://rustdesk.com/docs/en/self-host/),
[Parsec platform compatibility](https://support.parsec.app/hc/en-us/articles/32381568346644-Hardware-and-Software-Compatibility),
[Parsec Linux setup](https://support.parsec.app/hc/en-us/articles/32381552552340-Install-Parsec-App-on-Linux).
Les limites de plateforme actuelles de DeskPort sont indiquées ci-dessus ; ce tableau n'implique ni
une parité de fonctionnalités sur tous les systèmes, ni un avantage de performance mesuré.

Voir les [notes de version 2.9.8](../releases/RELEASE_2.9.8.md),
l'[architecture](../ARCHITECTURE.md) et la [feuille de route](../ROADMAP.md).

## Compiler et exécuter sous Linux

Avec Nix et les flakes activés :

```sh
git clone https://github.com/keithxc/deskport.git
cd deskport
nix build
./result/bin/deskport
```

Les dépendances sources tierces du visualiseur sont intégrées au dépôt (vendored) ; le cœur partagé et
les entrées de build Nix restent des dépendances externes épinglées. Les builds natifs doivent initialiser
`shared/deskport-core`. Voir [docs/VENDORED.md](../VENDORED.md).
Pour la configuration SSH, la gestion locale de l'hôte, les prérequis VPS et Omarchy/Hyprland,
voir le [guide CLI](../CLI.md). `deskport doctor` vérifie les prérequis d'hébergement ;
`deskport status --json` inspecte l'instance en cours sans ouvrir de fenêtre.
`nix run . -- --help`

Pour un build natif modifiable :

```sh
git submodule update --init shared/deskport-core
nix develop
mkdir -p build
cd build
qmake ../moonlight-qt.pro CONFIG+=disable-prebuilts
make -j4
./app/deskport
```

Les noms de fichiers du projet upstream restent inchangés pour que le fork reste facile à relire.

## Qu'est-ce qui diffère de Moonlight ?

- Hôte Sunshine intégré avec approbation des appareils, reprise de session et réglages par appareil.
- Les sessions restent connectées lorsque le visualiseur est masqué ; rappelez-le depuis la zone de notification/barre des menus.
- Accès par navigateur en HTTPS servi par les hôtes de bureau.
- Exécutable `deskport` distinct, espace de noms de réglages Qt `DeskPort` et
  identifiant d'application Linux `io.github.keithxc.DeskPort`.
- Streaming fenêtré et contrôle par pointeur absolu par défaut.
- Coupure du son en cas de perte du focus ; optimisation pour les jeux, souris à la manette, mode multi-manettes,
  entrée manette en arrière-plan et présence Discord désactivés par défaut.
- Pas d'invites de mise à jour de Moonlight upstream pour cette application indépendante.
- Un environnement Nix verrouillé et un flux de build Linux.

L'interface de bureau propose des pages Appareils, Partage et Réglages, avec sélection de la langue
et des autorisations d'hôte distinctes. Fermer le visualiseur garde sa session disponible et ouvre la liste des appareils.
Un appareil actif propose Retour au bureau ; les autres appareils affichent leurs détails jusqu'à ce que la
session en cours soit déconnectée. Épinglez les appareils fréquemment utilisés et choisissez une liste compacte
ou des cartes. L'apparence suit le système, avec possibilité de forcer le mode clair ou sombre.

## Portée des plateformes

Voir le [tableau des plateformes](#plateformes-prises-en-charge) ci-dessus pour l'état de chaque
plateforme. Les versions de bureau couvrent macOS Apple Silicon, Linux x86_64 et Windows x64
à la fois comme visualiseur et comme hôte ; les applications mobiles sont uniquement des clients.

La prise en charge des plateformes clientes et celle des hôtes sont distinctes : un hôte Mac ne nécessite pas
de client DeskPort pour Mac. Le décodage matériel, l'entrée en direct, la qualité d'image et la latence de rappel nécessitent
des tests en session réelle ; une compilation réussie ne les établit pas.

## Prochain jalon

Garder une session connectée pendant **50 cycles masquer/afficher**, afficher la fenêtre sur
l'espace de travail actuel et rendre l'entrée locale de manière fiable. Mesurer la latence des nouvelles images
et la consommation de ressources en arrière-plan séparément de l'apparition de la fenêtre.

Voir [la feuille de route](../ROADMAP.md) pour les critères d'acceptation et les fonctionnalités reportées,
et les [notes upstream](../UPSTREAM.md) pour la provenance et les limites de maintenance.

## Validation

```sh
nix build
python3 scripts/deskport-smoke.py ./result
```

Le test de fumée utilise des répertoires temporaires de configuration/cache XDG et une plateforme Qt
hors écran. Il ne s'appaire avec aucun hôte, ne lance pas de flux et n'injecte aucune entrée.

## Commandes de bureau au quotidien

Fermer une fenêtre laisse DeskPort tourner dans la zone de notification/barre des menus. Utilisez **Open DeskPort**
pour le rappeler, **Disconnect viewer** pour mettre fin uniquement à la connexion en cours, ou
**Quit DeskPort** pour quitter le service. Le partage local continue lorsqu'un visualiseur est fermé.

Le partage du presse-papiers en texte brut et la capture des raccourcis système sont activés par défaut sur
les deux appareils liés. Les changements de réglages s'appliquent après reconnexion. Seules les nouvelles copies sont
partagées, jusqu'à 1 Mio. Les images et fichiers pris en charge sont récupérés à la demande entre
pairs de bureau compatibles ayant activé l'option ; voir les [limites](../CLIPBOARD.md). En mode pointeur
de bureau, le routage du clavier suit le pointeur dans la vidéo ayant le focus.
**Ctrl+Alt+Shift+Z** libère l'entrée ;
**Ctrl+Alt+Shift+Q** déconnecte le visualiseur. Cliquez à l'intérieur pour reprendre l'entrée après
une libération explicite. Les raccourcis réservés par le système dépendent du compositeur du bureau.

Le démarrage à l'ouverture de session et la récupération nécessitent une session graphique active. Voir
[vérifications d'acceptation et limites](../INPUT_SERVICE_ACCEPTANCE.md) avant de compter
sur un ordinateur pour un accès sans surveillance.

## Licence et attribution

DeskPort est un dérivé indépendant de [Moonlight Qt](https://github.com/moonlight-stream/moonlight-qt),
initialement basé sur la v6.1.0. Ce n'est pas une version officielle de Moonlight ou de Sunshine.
Moonlight fournit la base du streaming ; [Sunshine](https://github.com/LizardByte/Sunshine)
est intégré aux paquets hôtes macOS, Windows et Linux (hors Flatpak, limité à l'affichage) et fourni par le paquet Nix Linux.
Les services Sunshine installés séparément restent indépendants.

GPL-3.0-or-later ; voir [LICENSE](../../LICENSE), les mentions de source conservées et la
licence de chaque dépendance intégrée listée dans [docs/VENDORED.md](../VENDORED.md). La documentation d'origine est conservée dans
[README.upstream.md](README.upstream.md).

### Diagnostic et retours

Les journaux de diagnostic sont activés par défaut. Reproduisez le problème,
puis créez un ZIP des journaux et ouvrez un brouillon d'issue GitHub. Vérifiez le ZIP avant de le joindre :
les issues GitHub sont publiques, et DeskPort ne téléverse ni ne soumet rien à votre
place. Voir [données de diagnostic et limites](../DIAGNOSTICS.md).
