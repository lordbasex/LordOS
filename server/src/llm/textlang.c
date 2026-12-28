/* textlang.c — the language of a text, by its script and its commonest words (see textlang.h). Pure. */
#include "textlang.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The commonest words of each language written in Latin or Cyrillic letters, with and without their accents (people type
 * "manana", "voce"): function words by hand, and the most frequent ones of half of LordOS's own translations (the other
 * half is what the accuracy in docs/AI.md is measured on). A word that only one of them has weighs 3, one that two share
 * 2, one that more share 1. Data, not interface text. */
static const struct { const char *code, *words; } WORDS[] = {
    { "en", "the and you that is for with this are have your not be will of to it we can my me i in on was at but they he she do does did don't dont from what when "
            "which would could should please thanks hello if so there their been has had an as our out about get how who like just know want need by or all any more "
            "some then than were am im i'm it's its one into no app folder apps computer only file open files again use system disk isn't can't network settings "
            "nothing up them name couldn't password key read account new own off screen choose back package save saved copy first time invalid desktop another now "
            "start change too window show next other running yet try card image needs trash already here every list free text session add without update download "
            "per log data valid charge go a table come most test camera cancel min may profile install display over device sign fi e version once restart ai" },
    { "es", "que el los las en y por para con una es no se lo del su al muy pero gracias hola yo tu mi te le les me ya si sí más mas está esta este esto estoy como "
            "cómo cuando cuándo porque qué donde dónde un unos hay ser soy son fue era tiene tengo puede puedo quiero hacer también tambien usted nos ayer mañana "
            "hoy todo nada bien sin sobre entre desde hasta buenas buenos días dias algo así asi nose aver haber vas va voy ir venir llamo llamame decime mandame de "
            "la a o e pudo apps solo carpeta archivos app archivo sistema pantalla disco sesión nuevo abrir cuenta red copia nombre guardar imagen clave otra cada "
            "sus ajustes equipo usar todavía ventana servidor ahora lista tamaño vez copias antes cambiar carpetas ni elegí papelera versión quitar después necesita "
            "paquetes texto datos ese esa tarjeta mostrar inicio leer arranque batería cámara paquete uso tabla usa espacio están todos u uno programa min dos placa "
            "van fi vos deja" },
    { "pt", "que não nao de para com uma um os as do da em você voce é por mais se no na nos nas ao à às dos das obrigado obrigada também tambem eu ele ela isso "
            "este esta está meu minha seu sua muito bom boa oi olá ola foi ser são sao tem tenho pode posso quero fazer quando como porque onde já ontem amanhã "
            "amanha hoje mas ou sem sobre até ate pelo pela gostaria a o e possível apps pasta app arquivos novo só arquivo sistema disco tela área rede nada conta "
            "abrir senha nome há trabalho chave imagem cópia salvar nenhum ainda precisa sessão cada partição neste placa escolha usar janela servidor lo então "
            "agora vídeo antes ajustes seus depois pastas outro todos versão deste lista esse cópias texto mostrar estão pacotes demais espaço nem remover dados uso "
            "download data dias usa salva mostra algo los programa vez min la arranque som desde dia muda fi use entre" },
    { "fr", "le les et des est que pour vous pas une un dans sur avec ce qui je nous merci la du au aux il elle on ne se sa son ses mon ma mes tu te mais ou où si "
            "ça ca c'est cette ces être etre avoir ai as suis sont été ete fait faire peux peut veux bonjour salut plus très tres bien tout quand comme parce chez "
            "encore leur votre notre j'ai d'un à a de l' d' en n'est n'a dossier fichiers apps par cet non fichier système disque passe app compte réseau carte nom "
            "jour rien aucun réglages clé mot autre valide sans aucune depuis pu nouveau bureau ouvrir ni fenêtre session installé serveur version cours l'écran "
            "dossiers écran déjà chaque charge texte utiliser liste l'app afficher trop paquets image même données paquet vos go table copie test ci min profil mo "
            "dont y fi là" },
    { "it", "il che di non per una un sono della del con ma questo questa come gli è anche grazie la le lo i nel nella al alla ho hai ha abbiamo mi ti ci si se più "
            "piu molto quando dove perché perche cosa ciao buongiorno essere avere fare posso puoi può puo voglio sta sto stato ieri oggi domani tutto bene senza da "
            "dal dei delle mio mia tuo a o e in file app su computer cartella solo disco schermo scheda password sistema rete viene prima nome tua nuovo nessun usa "
            "ancora scegli chiave suo account nulla mostra copia ogni nessuna qui quindi apri finestra vengono ora sessione già altro uno cartelle versione spazio "
            "cestino testo riprova sua dopo avvio batteria download salva tabella era alle system data l'app torna ne tra desktop copie test te uso min voce va mai "
            "fi tu fa ai" },
    { "de", "der die und das ist nicht bin bist sie ich mit für fur ein eine den auf zu wir danke im von dem des es er bei nach als auch aber oder wenn weil dass was wie wo "
            "sind war waren hat habe haben hatte kann können konnte muss will möchte mir mich dir dich uns ihr ihre mein meine dein kein keine noch schon sehr gut "
            "heute gestern morgen hallo bitte einen einem einer zum zur aus um bis werden in wird app apps ordner du computer wurde nur dieser dateien diese datei "
            "dieses diesem erneut sich an nichts öffnen neu fenster mehr unter läuft passwort alle deine konto ohne system anderen netzwerk über erstellt größe "
            "entfernt wähle bereits geöffnet version daher ändern sitzung hier geändert jetzt andere beim update download image lang kamera am start desktop name "
            "test liste min profile text nie profil kopie ki so leer da paket e" },
    { "nl", "de het een en van is niet dat je ik voor met op zijn te we bedankt dit die er aan in om maar ook als bij naar uit nog wel geen heb heeft hebben had was "
            "waren kan kunnen moet wil mijn jouw uw ons onze wat hoe waar wanneer omdat hallo graag gisteren morgen vandaag over dan zo al veel meer u jij hij zij "
            "deze worden of kon wordt computer apps opnieuw app alleen ze map schijf andere bestand staat niets open bewaard gebruik tot account scherm kies "
            "gebruikt eigen toe door nodig nu systeem naam elke hem zonder gemaakt netwerk dus start sleutel venster één sluit nieuwe alle grootte mappen partitie "
            "probeer openen sessie draait hier camera zoals versie eerst tekst pakket update download per image lang na back test min kopie sta pas mag up ai" },
    { "ca", "el els les de i en per amb una un és es no del molt gràcies gracies la que al als va han ha hem he si sí però pero aquest aquesta això aixo com quan "
            "perquè perque on són son estic estan està també tambe més mes bé dels meu meva teu seva hola puc pots pot vull fer ahir avui demà dema ser tot res "
            "sense a o s'ha pogut hi fitxers carpeta instal s'està només servir cap ho pantalla sessió fitxer torna sistema té disc apps nom xarxa còpia compte ja "
            "mostra seu app des clau tria encara teva imatge obre memòria partició fa fes lat ara finestra targeta servidor fins després així provar còpies ni cada "
            "carpetes paperera text versió llegir dades cancel massa abans llista desa paquets mida altres d'aquest afegeix vols d'un data nou l'app seus ne sobre "
            "paquet los programa lo min has cosa dos so dia placa pas van mai et fi tu se copia vídeo" },
    { "pl", "nie się sie jest że ze na to do jak co ale tak dla czy po jestem dziękuję dziekuje w z i o od za ma mam są sa być byc był byl była tym tego ten ta te "
            "mi mnie ci już juz tylko może moze można mozna gdy kiedy gdzie bardzo proszę prosze wczoraj jutro dzisiaj cześć przez przy oraz lub udało ponownie go "
            "pliki aby brak bez plik folder nic działa je tej jego wybierz plików jeszcze jej dysk więc hasło komputer partycji otwórz teraz jako system ekranu niż "
            "ani ekran dysku usuń kopii nazwa które pliku spróbuj zapisać dodaj zapisz rozmiar konto miejsce zostanie pamięć androida wymaga ich okno nigdy hasła "
            "sieci pokaż ją najpierw konta kopie został obraz inne więcej klucz folderu tekst wszystko albo możesz tutaj zostało data kamera programu a test tam min "
            "profile profil by lista fi tu we ai" },
    { "ro", "și si este nu că ca la pe cu pentru un mai sunt care vă va mulțumesc multumesc o în in din de al ai am are fi fost să sa ce cum când cand unde dar sau "
            "eu tu el ea îmi imi îți mi mă ma te ne foarte bine azi ieri mâine maine bună buna acest această aceasta tot toate după dupa prin a se putut poate nou "
            "doar fișiere computer le dosar nimic fără l încă deschide au dvs îl fișier rulează dosarul acum rețea sistem setări așa fiecare există până nume disc "
            "nicio rezervă ale cel instalat pornire niciun deja timp aici ul pot alegeți ecran fișierul cont dacă copie prea gunoi afișează pachete ar nevoie "
            "partiții coșul într înainte adaugă șterge numele anulează imagine caută parola salvează sistemul era jos data valid uz ele bara salva ia desktop prima "
            "test camera min voce text profil una placa lista ei ta e card i sus copia" },
    { "tr", "ve bir bu için icin ile da de ne çok cok değil degil ama gibi daha teşekkürler tesekkurler merhaba ben sen biz siz o var yok mi mı mu mü ki en her şey "
            "sey nasıl nasil neden zaman olarak olan sonra önce once kadar bana sana lütfen lutfen dün dun bugün bugun yarın yarin iyi veya hiç yeniden i yalnızca "
            "dosya ya geri uygulama klasör yeni başka hiçbir ekran açık oturum aç kendi bağlantı sistem geçersiz disk parola seçin ağ fazla yüklü yüzden tüm henüz "
            "bölüm paket çöp onu ana dosyalar son zaten diğer ayarlar göster adı sonraki artık görüntü deneyin bağlı boş büyük bölümü dosyası açın burada geçerli "
            "test bellek masaüstü anahtar kapalı kapat kart sürücü içinde izin tam şifreli metin eski ekle asla hesap kaydet klasörü tek ses devam saat yer al "
            "kamera edildi fare ara a giriş edin az sil liste profil gün onun anda ona onları not fi e diski açar sa an iki sesi" },
    { "az", "və bir bu üçün ilə də ki deyil amma mən təşəkkür edirəm salam sən biz siz o var yox nə çox kimi daha hər necə niyə sonra əvvəl qədər mənə sənə zəhmət "
            "olmasa dünən gün sabah yaxşı ya olan i yenidən yoxdur heç istifadə mümkün et yalnız olmadı onu tətbiq fayl edin edir ehtiyat yeni öz bilər əlavə artıq "
            "başqa onun ona görə disk qovluq hələ seçin da sistem bütün aç geri bilmədi un ən şəbəkə vaxt parol bərpa bölmə etmək bilməz cəhd yararsız olunur "
            "kompüter veb fayllar son proqram yer daxil digər açar paket nüsxə ləğv faylı ekran açıq saxla onları işləyir göstər lazımdır növbəti tətbiqi sil giriş "
            "yaddaş edildi dəfə adı zibil burada davam əvvəlcə boş ev tam qovluğu u kart dan şey masaüstü kamera ola in a açın saat az test bağlı profil obraz "
            "bağlantı zaman fi diski iki" },
    { "id", "dan yang di ini itu untuk dengan tidak ada saya kami akan dari bisa kamu saja ke pada adalah juga sudah belum karena kalau jika atau apa bagaimana "
            "kapan dimana terima kasih halo aku anda kita mereka dia sangat lebih harus mau ingin kemarin besok hari oleh dalam lagi tapi gak nggak dapat aplikasi "
            "berkas folder komputer hanya disk layar saat lain sistem sandi kunci kata partisi nama ulang disimpan berjalan akun sendiri valid paket jaringan baru "
            "pilih sedang mesin satu tanpa buka cadangan memiliki hapus semua jendela dihapus tetap mulai masuk desktop bukan kartu lalu setiap gambar profil papan "
            "selesai dimulai sesi daftar jadi simpan setelah coba sebagai teks versi sampah milik sini terlalu terbuka kembali ukuran file memakai waktu sampai "
            "kamera tabel bawah gunakan halaman image per log boleh data telah sana keluar dibuka dipasang seperti sehingga instal izin fi tetapi semula muat tak ai" },
    { "ms", "dan yang di ini itu untuk dengan tidak ada saya kami akan dari boleh awak sahaja tak ke pada adalah juga sudah belum kerana kalau jika atau apa "
            "bagaimana bila terima kasih anda kita mereka dia sangat lebih mesti mahu semalam esok hari oleh dalam lagi tetapi hendak ialah apl tiada dapat fail "
            "semula ia folder komputer daripada lain cakera laluan sistem dipasang kunci satu disimpan kata hanya nama setiap sendiri akaun tetapan keluar apabila "
            "sah partisi skrin log bukan sandaran berjalan pakej sedang pilih turun baharu buka kini telah papan masuk jadi imej pemacu desktop kad muat semua "
            "peranti tanpa profil paparan pelayan selesai mesin senarai dibuka masa simpan sesi semasa cuba sebagai seperti teks jadual tong sampah saiz sini versi "
            "sehingga terlalu halaman bawah data sana kamera aplikasi saat mulai min gambar had terbuka but waktu mula fi milik kembali gunakan ai" },
    { "fil", "ang ng mga sa na at ay ko mo ako hindi po salamat ka si ni kay ito iyon yung para may wala siya kami tayo sila ba pa lang naman kung kapag dahil gusto "
            "puwede pwede kumusta paano ano saan bakit kahapon bukas ngayon niya nila natin namin aking iyong i app naka walang o file nito folder isang computer "
            "install save nang disk mula mag system pag ibang password ulit account network bawat package key pangalan window lahat ma download setting nasa screen "
            "kaya isa wastong sign hanggang muli bagong desktop gamit in on card device mas buksan itong profile off bilang restart update display pumili session "
            "pang gamitin laki di habang iyan larawan susunod bago oras encrypt listahan camera image iba ipakita table maaaring log data charge settings dapat din "
            "out a start name read test min text pero ini fi time dina up only" },
    { "sv", "och att det som är ar en på pa för for med inte jag har vi tack ett den de av till om men eller så sa kan ska vill var när nar hur vad varför varfor "
            "från fran mig dig sig min mitt din du han hon hej mycket bra idag igår igar imorgon efter ut upp hade blir också i här kunde igen appar bara datorn "
            "filer ingen inget finns dess bort än öppna in alla inga dem mapp välj lösenord spara ta körs app fönster visa utan nu stäng starta annan appen varje "
            "fil andra vid namn ändra redan använder försök disken dina tillbaka använda filen lägg senaste nästa skärmen storlek först ditt sin sök mappen aldrig "
            "använd sparas visas startar används behöver enheten får kontot något tar ny sedan ogiltig system per data t ser sina kamera konto a start test text "
            "profil session disk fel lista just paket ha fi e version del ai se" },
    { "fi", "ja on ei se että etta mutta kun ole olen tämä tama minä mina kiitos hei sinä sina hän han me te he oli ovat olla en et voi voin voit pitää mitä mita "
            "miten missä missa milloin koska jos tai myös myos vain nyt eilen tänään tanaan huomenna hyvä hyva hyvin mun sun minun sinun joka jotka kuin vielä sen "
            "voitu sitä ne n tämän mitään valitse avaa kaikki tällä käyttää joten kansio poista lisää tiedosto sovellus näytä koko tässä käytössä jo pois tätä liian "
            "eikä ennen yritä nimi tallenna ilman levy käytä käyttöön uusi eivät koskaan ensin tarkista valmis lukea ikkuna jälkeen toimii muuttaa poistaa näyttö "
            "yksi toinen kopioi salasana enää osio verkko takaisin muuta sulje mt päällä tilaa tilin yhteys kohdassa käytöstä niitä alle kamera akun a saa alla min "
            "tuo fi" },
    { "hu", "és es az hogy nem egy is van de meg ez köszönöm koszonom a én en te ő mi ti ők volt lesz vagy ha mert mint csak már mar még most ma tegnap holnap szia "
            "nagyon jó jo mit hol mikor miért miert kell tudok tud lehet ezt azt nekem neked akkor be ki el fel nincs sikerült z újra saját minden sem fájl ezen "
            "mappa új ezért semmi lemez itt másik mentés őket fut rendszer le fájlok túl nélkül teljes csomag fiók más lett amíg után alatt ehhez vissza szabad "
            "eszköz előbb soha át jelszó hálózati ebben lévő próbálja ablak érhető gép ennek kulcs asztal által mégse működik távoli mentve partíció hely ön t ide "
            "képernyő kép hálózat menteni összes vannak kamera n ne on profil lista os mag fi e" },
    { "lt", "ir kad yra ne su tai į kaip bet aš as ačiū aciu tu jis ji mes jūs jus jie buvo bus ar o iš is ant prie dėl del nuo po per už uz labas labai gerai "
            "šiandien vakar rytoj man tau mano tavo ką ka kur kada kodėl jei arba dar jau tik gali galiu reikia noriu nepavyko nėra jūsų programa naujo šis kartą jo "
            "jos kai failai įrašyti šiame failų jį savo šio todėl failas nei naudoti veikia vaizdo kol negalima be ekrano ją aplankas programų sistemos iki kas "
            "niekas sistema čia dabar kopijos rodyti vėl diskas juos tinklo ši turi atšaukti negali jų aplanką kopija šį niekada neturi aplanko būti naudoja daugiau "
            "ištrinti aplanke prieš disko nieko pridėti namų paketų ko data kamera kartu to a min tuo ten kita fi di visas" },
    { "sw", "na ya wa kwa ni la za katika hii kwamba asante cha vya hiyo huu huo mimi wewe yeye sisi nyinyi wao habari sana lakini au kama pia si hapana ndiyo leo "
            "jana kesho nini wapi lini jinsi yangu yako yake yetu wake kuwa kufanya tafadhali ili bila baada kabla kwenye programu faili hakuna folda kompyuta tena "
            "kazi diski skrini sahihi kila mfumo kutoka hifadhi zaidi upya moja picha tu akaunti jina nakala mtandao eneo hadi nenosiri chagua sasa bado chini "
            "nyingine ufunguo kadi rudufu kwanza fungua hapa wasifu pekee seva ukubwa hiki ndani tayari huduma haiwezi orodha mashine muda wakati sauti kipindi saa "
            "dirisha hili nafasi hali mahali haina toleo tupio onyesha kuwasha wavuti hivyo ubao mara mno kifaa kamera juu iko michoro yenyewe data mpya zote betri "
            "pa hai ile fi wala ai" },
    { "vi", "và của cua là la không khong có co những cho người nguoi này một mot tôi toi bạn ban được duoc các cac với voi trong để de khi đã da sẽ se đang thì thi "
            "mà ma rất rat cảm ơn xin chào hôm qua nay ngày mai anh em chị gì ở ra vào nhưng hoặc nếu vì mình thể dụng máy ứng lại mục hình tệp lưu nó cài động dùng "
            "trên bản thư bị tính kết chỉ hãy từ mở bộ sao màn trình đổi đặt khởi ổ đó chưa chạy chọn đĩa ảnh khác tải mật khóa thay lần phân khẩu hệ vùng mã xóa ký "
            "tài nhập tên kiểm tra hiện nối tự hợp báo mới đọc đến cửa thống tắt phải nào cần ghi trước phiên giữ giờ lệ chúng danh thử khoản độ mạng nhớ gói đầu "
            "dừng đây con vi to in hay do camera hai ba so fi sau card an di ai" },
    { "bg", "и на да се ще че не е за от са си с в по как но или това аз ти вие ми ви благодаря здравей много може има няма съм беше след преди когато защо къде "
            "вече само още при този можа го отново компютър папка бъде файлове тази работи без нищо му използва файл до като ги които който изберете всички име плот "
            "отвори копие затова парола паролата докато дял все твърде уеб акаунт папки система тук ли могат във всеки диска първо кошчето екрана карта най версия "
            "папката я прозорец към копия диск запази един никога опитайте ключ данни памет иска него пакети ако текст екран друг програма място код а програми час "
            "размер то раздел fi запис би" },
    { "ru", "и в не на что с по как это я вы мы он она но или для от из за так же бы мне вам спасибо привет очень можно есть нет был была если когда почему где уже "
            "только ещё еще при его все всё могу хочу удалось этот этом файл этого снова чтобы к файлы их без ничего может пока открыть запись удалить до её нельзя "
            "больше работает поэтому пароль диск имя записи выберите папка этой после у размер папку папки раздел они веб копии сети слишком будет сейчас данные "
            "ключ файлов которые через то окно добавить загрузки а изменить здесь текст разделов доступ экрана показать сначала место система учётной рабочий стол "
            "папке поиск много раз диска карта код него fi копия версия" },
    { "uk", "і в не на що з по як це я ви ми він вона але або для від із за так же би мені вам дякую привіт дуже можна є немає був була якщо коли чому де вже тільки "
            "ще при його все можу хочу та й у вдалося до лише цей знову файл цьому програми файли щоб нічого має може без цього її відкрити їх запис час працює диск "
            "зберегти чи пароль під виберіть після програма більше тека розділ буде копії теку розмір тому файлів а теки вони які через ключ змінити додати доступ "
            "вікно вимкнено тут зараз мережі розділів раз дані показати який поки видалити система екран текст усі екрана програм ніколи с диска записи пакети код "
            "fi уже" },
};
#define NWORDS (sizeof WORDS / sizeof *WORDS)

/* one UTF-8 character; *p goes past it. Invalid bytes are read one by one. */
static uint32_t next_char(const char **p) {
    const unsigned char *s = (const unsigned char *)*p;
    uint32_t c = s[0];
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (n) c &= 0x3fu >> n;
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xc0) != 0x80) { *p += 1; return 0xfffd; }
        c = c << 6 | (s[i] & 0x3f);
    }
    *p += n + 1;
    return c;
}

/* lower case of the letters these languages use: ASCII, Latin-1, Latin Extended-A and Additional by their pairs */
static uint32_t lower(uint32_t c) {
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c >= 0xc0 && c <= 0xde && c != 0xd7) return c + 32;
    if (c == 0x130) return 'i';
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177) || (c >= 0x218 && c <= 0x21b) || (c >= 0x1e00 && c <= 0x1eff) || c == 0x1a0) return c | 1;
    if (c == 0x1af) return 0x1b0;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e)) return c & 1 ? c + 1 : c;
    if (c == 0x18f) return 0x259;       /* Ə */
    if (c >= 0x410 && c <= 0x42f) return c + 32;
    if (c >= 0x400 && c <= 0x40f) return c + 80;
    if (c == 0x490) return 0x491;
    return c;
}
static int is_latin(uint32_t c) { return (c >= 'a' && c <= 'z') || (c >= 0xdf && c <= 0x24f && c != 0xf7) || c == 0x259 || (c >= 0x1e00 && c <= 0x1eff); }

static int is_cyr(uint32_t c) { return c >= 0x430 && c <= 0x4ff; }

static int has_word(const char *list, const char *w, size_t n) {
    for (const char *p = list; (p = strstr(p, w)); p += n)
        if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return 1;
    return 0;
}

static int has_char(const char *set, uint32_t c) {
    while (*set) if (next_char(&set) == c) return 1;
    return 0;
}

/* letters that (almost) only one of the languages writes */
static const struct { const char *code, *letters; } LETTERS[] = {
    { "es", "ñ¿¡" }, { "pt", "ãõ" }, { "de", "ß" }, { "pl", "łąęćńśźż" }, { "ro", "șță" }, { "tr", "ğış" }, { "az", "ə" }, { "sv", "å" },
    { "hu", "őű" }, { "lt", "ėųįū" }, { "vi", "ơưđạảấầẩẫậắằẳẵặẹẻẽếềểễệỉịọỏốồổỗộớờởỡợụủứừửữựỳỵỷỹ" }, { "fr", "œç" }, { "uk", "іїєґ" }, { "ru", "ыэё" }, { "bg", "ъщ" },
};

/* sure: only a language it can be told by; else the likeliest one, or NULL with nothing to go by */
static const char *judge(const char *utf8, int sure) {
    if (!utf8) return NULL;
    long latin = 0, cyr = 0, arab = 0, han = 0, kana = 0, hang = 0, thai = 0, beng = 0, deva = 0, greek = 0;
    long ur = 0, fa = 0, hant = 0, hans = 0;
    int score[NWORDS] = { 0 }, hits[NWORDS] = { 0 }, letters[NWORDS] = { 0 }, words = 0;
    char w[48];
    size_t wn = 0;
    const char *p = utf8;
    for (long left = 6000;; left--) {
        uint32_t c = *p && left > 0 ? next_char(&p) : 0;
        c = lower(c == 0x2019 ? '\'' : c);
        int lat = is_latin(c), cy = is_cyr(c);
        cyr += cy;
        if (c) for (size_t i = 0; i < sizeof LETTERS / sizeof *LETTERS; i++)
            if (c >= 0x80 && has_char(LETTERS[i].letters, c))
                for (size_t k = 0; k < NWORDS; k++) if (!strcmp(WORDS[k].code, LETTERS[i].code)) letters[k]++;
        if (lat || cy || (c == '\'' && wn)) {
            latin += lat;
            if (wn < sizeof w - 4) {
                if (c < 0x80) w[wn++] = (char)c;
                else if (c < 0x800) { w[wn++] = (char)(0xc0 | c >> 6); w[wn++] = (char)(0x80 | (c & 0x3f)); }
                else { w[wn++] = (char)(0xe0 | c >> 12); w[wn++] = (char)(0x80 | (c >> 6 & 0x3f)); w[wn++] = (char)(0x80 | (c & 0x3f)); }
            } else wn = 1, w[0] = '\'';   /* longer than any word of the lists: read on, counted, never found */
            continue;
        }
        if (wn) {
            while (wn && w[wn - 1] == '\'') wn--;
            w[wn] = 0;
            words++;
            unsigned in = 0;
            int n = 0;
            for (size_t k = 0; wn && k < NWORDS; k++) if (has_word(WORDS[k].words, w, wn)) { in |= 1u << k; n++; }
            for (size_t k = 0; k < NWORDS; k++) if (in >> k & 1) { score[k] += n == 1 ? 3 : n == 2 ? 2 : 1; hits[k]++; }
            wn = 0;
        }
        if (!c) break;
        if (c >= 0x600 && c <= 0x6ff) {
            arab++;
            if (has_char("ٹڈڑںےہ", c)) ur++;
            if (has_char("پچژگکی", c)) fa++;
        } else if (c >= 0x4e00 && c <= 0x9fff) {
            han++;
            if (has_char("這個們來說為時會國對與還麼樣當應過請問謝電話開關後點無學發現東車見長門書買賣嗎", c)) hant++;
            if (has_char("这个们来说为时会国对与还么样当应过请问谢电话开关后点无学发现东车见长门书买卖吗", c)) hans++;
        } else if (c >= 0x3041 && c <= 0x30ff) kana++;
        else if (c >= 0xac00 && c <= 0xd7a3) hang++;
        else if (c >= 0xe01 && c <= 0xe5b) thai++;
        else if (c >= 0x980 && c <= 0x9ff) beng++;
        else if (c >= 0x900 && c <= 0x97f) deva++;
        else if ((c >= 0x370 && c <= 0x3ff) || (c >= 0x1f00 && c <= 0x1fff)) greek++;
    }
    /* another script than Latin: it is the text's when it has more letters than the Latin words in it (names, brands).
     * A Chinese or kana character says about as much as three Latin letters. */
    long other[] = { cyr, arab, (han + kana) * 3, hang * 3, thai, beng, deva, greek };
    long most = 0, total = latin;
    size_t which = 0;
    for (size_t i = 0; i < sizeof other / sizeof *other; i++) { total += other[i]; if (other[i] > most) { most = other[i]; which = i; } }
    if (total < 2) return NULL;
    if (most * 2 > total && which) {
        if (most < 4) return NULL;
        switch (which) {
        case 1: return ur * 25 > arab ? "ur" : fa * 25 > arab ? "fa" : "ar";
        case 2: return kana * 10 > han ? "ja" : hant > hans ? "zh-Hant" : hans > hant ? "zh-Hans" : NULL;
        case 3: return "ko";
        case 4: return "th";
        case 5: return "bn";
        case 6: return "hi";
        default: return "el";
        }
    }
    int best = -1, second = -1;
    for (size_t k = 0; k < NWORDS; k++) {
        const char *l = WORDS[k].code;
        int cy = !strcmp(l, "ru") || !strcmp(l, "uk") || !strcmp(l, "bg");
        if (cy != (cyr > latin)) score[k] = hits[k] = 0;
        if (hits[k]) score[k] += letters[k] > 3 ? 6 : letters[k] * 2;
        if (best < 0 || score[k] > score[best]) { second = best; best = (int)k; }
        else if (second < 0 || score[k] > score[second]) second = (int)k;
    }
    if (!sure) return hits[best] ? WORDS[best].code : NULL;     /* even: the first of WORDS, the more used one */
    /* sure of it: two of its words at least, and clearly more than the next one */
    if (hits[best] < 2 || score[best] < 4 || score[best] * 10 < score[second] * 13 || score[best] * 6 < words) return NULL;
    return WORDS[best].code;
}

const char *textlang_of(const char *utf8) { return judge(utf8, 1); }
const char *textlang_guess(const char *utf8) { return judge(utf8, 0); }

static int group(const char *l) {
    static const char *const LIKE[][4] = { { "id", "ms" }, { "ru", "uk", "bg" }, { "ar", "fa", "ur" }, { "zh-Hans", "zh-Hant", "ja" }, { "es", "ca" }, { "tr", "az" } };
    for (size_t i = 0; i < sizeof LIKE / sizeof *LIKE; i++)
        for (size_t k = 0; k < 4 && LIKE[i][k]; k++) if (!strcmp(LIKE[i][k], l)) return (int)i + 1;
    return 0;
}

int textlang_changed(const char *text, const char *answer) {
    const char *a = textlang_of(text), *b = a ? textlang_of(answer) : NULL;
    if (!a || !b || !strcmp(a, b)) return 0;
    return !group(a) || group(a) != group(b);
}
