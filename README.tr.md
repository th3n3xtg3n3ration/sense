<p align="center"><img src="assets/banner.svg" width="100%" alt="Sense, yardımcısının etrafında kurulmuş bir işletim sistemi"></p>

<p align="center"><b>Ne istediğini söyle. Bilgisayar yapsın, göstersin, istersen geri alsın.</b></p>

<p align="center">
<a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="Lisans: MIT"></a>
<a href="ARCHITECTURE.md"><img src="https://img.shields.io/badge/written_in-C-blue.svg" alt="C diliyle yazıldı"></a>
<a href="docs/getting-started.md"><img src="https://img.shields.io/badge/runs_in-QEMU,_ARM64-e8a552.svg" alt="QEMU'da çalışır, ARM64"></a>
<a href="CHANGELOG.md"><img src="https://img.shields.io/badge/version-0.9,_unreleased-e8a552.svg" alt="Sürüm 0.9, henüz yayımlanmadı"></a>
</p>

<p align="center"><a href="README.md">English</a> · <a href="docs/README.md">Kılavuzlar</a> · <a href="ROADMAP.md">Yol haritası</a></p>

Sense sıfırdan yazılmış bir işletim sistemi. Altında Linux yok, içinde hazır kütüphane yok. Çekirdek, dosya sistemi, ağ,
pencereler, tarayıcı, JavaScript ve dil modelini çalıştıran motor bu depoda, C diliyle yazılı.

Tek bir fikri var: **yardımcı, bilgisayarın üstünde duran bir uygulama değil, bilgisayarın bir parçası.** Çekirdek de onun
senin sözünden çıkmamasını sağlıyor.

![Bir cümle uygulamaya dönüşüyor](docs/media/studio.webp)

<p align="center"><sub>Sistemin kendisinde kaydedildi. Bekleme kısmı hızlandırıldı, kaç kat olduğu filmde yazıyor.</sub></p>

> [!IMPORTANT]
> **Şu anki durum.** Sense çok genç. Apple işlemcili bir Mac'te, sanal makinede çalışıyor ve **gerçek bir bilgisayarda
> hiç açılmadı**. Güvenliğini dışarıdan kimse incelemedi. Meraklılar için; önemli belgelerin için değil.

## Hedef

Bugünün bilgisayarlarına yardımcı, onlarca yıl önce yapılmış sistemlerin üstüne bir sohbet penceresi koyularak eklendi. O
pencere bilgisayarı pek tanımıyor, yazdığını başkasının makinesine yolluyor, iş yaptığında da sistem onun yaptığını senin
yaptığından ayıramıyor. Biz tersinden kurulan bir bilgisayarın neye benzeyeceğini görmek istiyoruz:

- **Söylersin, olur.** Doğru pencereyi aramak yok. Tıklamak daha hızlıysa pencereler yine yerinde.
- **Evde kalır.** Model senin bilgisayarında çalışır. Hesap yok, sunucu yok, yazdıkların dışarı çıkmaz.
- **Geniş yetki, geri dönüş yolu.** Yardımcı neredeyse her şeyi yapabilir, çekirdeği bile değiştirebilir. Yaptığını,
  dokunamadığı bir kod denetler; iş önce denenir, sonra geri alınabilir.
- **Gizli bir şey yok.** Dosyalarını kim okudu, dışarı ne gitti, hangi cümlen başlattı, hepsini sorabilirsin.
- **Bir kişi okuyup anlayabilir.** Testler dışında yaklaşık 36.000 satır.

## Neler söyleyebilirsin

![Sohbette istekler hemen yapılıyor](docs/media/chat.webp)

| Yazdığın | Sense |
| --- | --- |
| `kiram ne kadar` | dosyalarına bakar, cevap verir |
| `vergi klasörü aç, kira.txt oraya taşı` | iki adımı önce dener, tek iş olarak yapar, **Geri al** sunar |
| `nefes egzersizi uygulaması yap` | uygulamayı yazar, dener, açar |
| `dosyalarımı kim okudu` | çekirdeğin tuttuğu izi gösterir |
| `gezgin yalnız wikipedia.org'a gitsin` | o andan sonra hiçbir programın kaldıramadığı bir sınır olur |
| `çekirdeği değiştir: baktığım pencere öne geçsin` | çekirdeğe bir parça yazar ve onu denemeye alır |

## Başka yerde görmediğimiz üç şey

Aradık, gözden kaçırmış olabiliriz. Biliyorsan söyle.

- **Yardımcının değiştirebildiği, denemesi hiç bitmeyen bir çekirdek.** Yeni parça bir an açık, bir an kapalı. Çekirdek
  kendini onunla ve onsuz sürekli karşılaştırır, zarar vereni atar.
- **Nedeni de yazan bir iz.** Okunan her dosyanın, gönderilen her baytın altında onu başlatan cümlen durur. Bunu
  bir model uydurmaz, çekirdek taşır.
- **Sana sunulmadan önce denenen planlar.** Adımlar önce dosyalarının üstündeki geçici bir katmanda çalışır.

![İz, sınır ve deneme](docs/media/decide.webp)

## Dene

```bash
brew install qemu lld
```

```bash
make run
```

Derleme birkaç saniye sürer ve hiçbir şey indirmez. Yardımcı için Google'ın Gemma 3 4B modeli gerekir; bu depoda yoktur ve
[kendi koşulları](https://ai.google.dev/gemma/terms) vardır. [Ollama](https://ollama.com) varsa Sense onu kendisi bulur
(3,3 GB):

```bash
ollama pull gemma3:4b
```

Yaklaşık 4 GB **boş** bellek ister; azsa cevaplar dakikalar sürer. Model olmadan geri kalan her şey çalışır. Sonra
`Ctrl+Space` tuşlarına bas. Türkçe için `türkçeye geç` yaz.

## Neleri yapamıyor

- **Bilgisayarında doğrudan çalışmıyor**, QEMU ister. Raspberry Pi 4'ün yalnız QEMU'daki hâlinde denendi.
- **Hep akıllı değil.** Model küçük. Küçük uygulamalar yazar, bu bir buçuk ile beş buçuk dakika sürer, bilgisayar meşgulse daha uzun; bazen yanılır, en çok
  da Türkçede.
- **Web'in tamamını göstermez.** Betik yok, oturum açma yok, IPv6 yok. Arap, Çin, Japon, Kore, İbrani ve Hint
  harfleri yok.
- **Tek parola** var, birden çok kullanıcı yok. Mikrofon yok.
- **Uzmana karşı sır tutacağını söyleyemeyiz.** Şifreleme testlerde standartlara uyuyor ama hiçbir uzman bakmadı.

Bütün olarak Windows, macOS ve Linux onlarca yıl ileride. Sırada ne olduğu [yol haritasında](ROADMAP.md), nasıl çalıştığı
[ARCHITECTURE.md](ARCHITECTURE.md) içinde. Kılavuzlar şimdilik yalnız İngilizce.

## Lisans

MIT. Yazı tiplerinin kendi lisansları var: [Inter ve Geist Mono](assets/LICENSE_OFL), [DejaVu](assets/LICENSE_DEJAVU).
Yazarken sonraki sözcükleri öneren küçük Türkçe model (`assets/anka.bin`) kardeş proje Anka'dan geliyor.
