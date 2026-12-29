// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu_text.h"

#include <array>
#include <utility>
#include "PC/Achievements.hpp"
#include "achievements.h"

namespace ui
{
namespace
{
struct Copy
{
    const char* title;
    const char* description;
};

struct Entry
{
    Copy text[MenuText::kTranslationCount];
    const char* number;
};

// Keep translations tied to the game's achievement IDs. Similar goals share
// one set of messages with a world, level or target number substituted for {n}.
const auto& Catalog()
{
    static const auto entries = [] {
        std::array<Entry, PC_ACHIEVEMENT_COUNT> out{};
        using Goal = std::pair<int, const char*>;
        const auto add = [&](std::initializer_list<Goal> goals, Copy fr, Copy de, Copy it, Copy es, Copy ja, Copy ko, Copy zh) {
            for (auto [id, number] : goals) out[id] = {{fr, de, it, es, ja, ko, zh}, number};
        };
        add({{PC_ACH_W1_TOWER, "1"}, {PC_ACH_W2_TOWER, "2"}, {PC_ACH_W3_TOWER, "3"},
              {PC_ACH_W4_TOWER, "4"}, {PC_ACH_W5_TOWER, "5"}, {PC_ACH_W6_TOWER, "6-1"},
              {PC_ACH_W6_TOWER_2, "6-2"}, {PC_ACH_W7_TOWER, "7"}, {PC_ACH_W8_TOWER, "8-1"},
              {PC_ACH_W8_TOWER_2, "8-2"}},
            {"Petite taille, grande tour ({n})", "Entre dans la tour en petit et bats Bowser Jr. au sommet sans grandir ni perdre de vie."},
            {"Klein im Turm ({n})", "Betritt den Turm in kleiner Form und besiege Bowser Jr. an der Spitze, ohne zu wachsen oder ein Leben zu verlieren."},
            {"Piccolo nella torre ({n})", "Entra nella torre in forma piccola e sconfiggi Bowser Jr. in cima senza crescere né perdere vite."},
            {"Pequeño en la torre ({n})", "Entra en la torre en forma pequeña y derrota a Bowsy en lo alto sin crecer ni perder vidas."},
            {"小さな挑戦者 ({n})", "ちびのまま塔に入り、パワーアップもミスもせず頂上でクッパJr.を倒す。"},
            {"작은 도전자 ({n})", "꼬마 상태로 탑에 들어가 파워업하거나 목숨을 잃지 않고 꼭대기에서 쿠파주니어를 쓰러뜨리세요."},
            {"小个子登高塔 ({n})", "以小个子形态进入高塔，不变身也不损失生命，在塔顶打败酷霸王Jr.。"});
        add({{PC_ACH_W1_CASTLE, "1"}, {PC_ACH_W2_CASTLE, "2"}, {PC_ACH_W3_CASTLE, "3"},
              {PC_ACH_W4_CASTLE, "4"}, {PC_ACH_W5_CASTLE, "5"}, {PC_ACH_W6_CASTLE, "6"},
              {PC_ACH_W7_CASTLE, "7"}},
            {"Château du monde {n}", "Termine le château du monde {n}."},
            {"Burg in Welt {n}", "Schließe die Burg in Welt {n} ab."},
            {"Castello del mondo {n}", "Completa il castello del mondo {n}."},
            {"Castillo del mundo {n}", "Completa el castillo del mundo {n}."},
            {"ワールド{n}の城", "ワールド{n}の城をクリアする。"},
            {"월드 {n}의 성", "월드 {n}의 성을 클리어하세요."},
            {"世界{n}的城堡", "通过世界{n}的城堡。"});
        add({{PC_ACH_W8_CASTLE, nullptr}},
            {"Château de Bowser", "Termine le château de Bowser dans le monde 8."},
            {"Bowsers Burg", "Schließe Bowsers Burg in Welt 8 ab."},
            {"Castello di Bowser", "Completa il castello di Bowser nel mondo 8."},
            {"Castillo de Bowser", "Completa el castillo de Bowser en el mundo 8."},
            {"クッパ城", "ワールド8のクッパ城をクリアする。"},
            {"쿠파성", "월드 8의 쿠파성을 클리어하세요."},
            {"酷霸王城堡", "通过世界8的酷霸王城堡。"});
        add({{PC_ACH_W1_COINS, "1"}, {PC_ACH_W2_COINS, "2"}, {PC_ACH_W3_COINS, "3"},
              {PC_ACH_W4_COINS, "4"}, {PC_ACH_W5_COINS, "5"}, {PC_ACH_W6_COINS, "6"},
              {PC_ACH_W7_COINS, "7"}, {PC_ACH_W8_COINS, "8"}},
            {"Pièces étoile du monde {n}", "Ramasse toutes les pièces étoile du monde {n}."},
            {"Sternenmünzen in Welt {n}", "Sammle alle Sternenmünzen in Welt {n}."},
            {"Monete Stella del mondo {n}", "Raccogli tutte le monete Stella del mondo {n}."},
            {"Monedas estrella del mundo {n}", "Consigue todas las monedas estrella del mundo {n}."},
            {"ワールド{n}のスターコイン", "ワールド{n}のスターコインをすべて集める。"},
            {"월드 {n}의 스타코인", "월드 {n}의 스타코인을 모두 모으세요."},
            {"世界{n}的星星币", "收集世界{n}的所有星星币。"});
        add({{PC_ACH_W1_POLES, "1"}, {PC_ACH_W2_POLES, "2"}, {PC_ACH_W3_POLES, "3"},
              {PC_ACH_W4_POLES, "4"}, {PC_ACH_W5_POLES, "5"}, {PC_ACH_W6_POLES, "6"},
              {PC_ACH_W7_POLES, "7"}, {PC_ACH_W8_POLES, "8"}},
            {"Drapeaux du monde {n}", "Atteins le sommet de tous les mâts du monde {n} en une seule session."},
            {"Fahnen in Welt {n}", "Erreiche in einer Sitzung die Spitze jeder Fahnenstange in Welt {n}."},
            {"Bandiere del mondo {n}", "Raggiungi la cima di ogni asta del mondo {n} in una sola sessione."},
            {"Banderines del mundo {n}", "Alcanza lo alto de todos los mástiles del mundo {n} en una sola sesión."},
            {"ワールド{n}の旗", "ゲームを終了せずにワールド{n}のすべてのゴールポールのてっぺんにつかまる。"},
            {"월드 {n}의 깃발", "게임을 종료하지 않고 월드 {n}의 모든 깃대 꼭대기에 매달리세요."},
            {"世界{n}的旗杆", "在一次游戏中登上世界{n}所有旗杆的顶端。"});
        add({{PC_ACH_ALL_EXITS, nullptr}},
            {"Tous les chemins", "Trouve toutes les sorties et utilise tous les canons."},
            {"Alle Wege offen", "Finde alle Ausgänge und benutze alle Kanonen."},
            {"Tutte le strade", "Trova tutte le uscite e usa tutti i cannoni."},
            {"Todos los caminos", "Encuentra todas las salidas y usa todos los cañones."},
            {"すべての道", "すべてのゴールを見つけ、すべての大砲を使う。"},
            {"모든 길", "모든 출구를 찾고 모든 대포를 사용하세요."},
            {"条条大路", "找到所有出口，用过所有大炮。"});
        add({{PC_ACH_ALL_SPENT, nullptr}},
            {"Jusqu'à la dernière", "Ramasse les 240 pièces étoile et dépense-les toutes."},
            {"Bis zur letzten Münze", "Sammle alle 240 Sternenmünzen und gib sie alle aus."},
            {"Fino all'ultima", "Raccogli tutte le 240 monete Stella e spendile tutte."},
            {"Hasta la última", "Consigue las 240 monedas estrella y gástalas todas."},
            {"最後の1枚まで", "スターコイン240枚を集めてすべて使う。"},
            {"마지막 한 개까지", "스타코인 240개를 모아 모두 사용하세요."},
            {"一枚不剩", "集齐240枚星星币并全部花掉。"});
        add({{PC_ACH_RED_HOUSE, nullptr}},
            {"Maison rouge", "Termine un niveau avec 11, 22 ou 33 au compteur pour faire apparaître une maison de Toad rouge."},
            {"Rotes Haus", "Beende einen Level mit 11, 22 oder 33 auf der Uhr, damit ein rotes Toad-Haus erscheint."},
            {"Casa rossa", "Termina un livello con 11, 22 o 33 sul timer per far apparire una casa di Toad rossa."},
            {"Casa roja", "Termina un nivel con 11, 22 o 33 en el contador para que aparezca una casa de Toad roja."},
            {"赤いキノピオの家", "残り時間の下2桁が11、22、33のどれかでゴールし、赤いキノピオの家を出す。"},
            {"빨간 키노피오의 집", "남은 시간 끝 두 자리가 11, 22, 33일 때 골인해 빨간 키노피오의 집을 여세요."},
            {"红色奇诺比奥之家", "剩余时间末两位为11、22或33时到达终点，让红色奇诺比奥之家出现。"});
        add({{PC_ACH_GUESS, nullptr}},
            {"Je l'avais dit !", "Dans une maison rouge, appuie avant de frapper le bloc et obtiens l'objet choisi. L pour le champignon, R pour la fleur de feu, bas pour la carapace bleue, haut pour le mini champignon."},
            {"Wie vorhergesagt", "Drücke im roten Haus vor dem Blocktreffer die passende Taste und erhalte das Item. L für Pilz, R für Feuerblume, unten für blauen Panzer, oben für Mini-Pilz."},
            {"L'avevo detto!", "Nella casa rossa premi il pulsante prima di colpire il blocco e ottieni l'oggetto scelto. L per il fungo, R per il fiore di fuoco, giù per il guscio blu, su per il minifungo."},
            {"¡Lo sabía!", "En una casa roja, pulsa antes de golpear el bloque y consigue el objeto elegido. L para el champiñón, R para la flor de fuego, abajo para el caparazón azul y arriba para el minichampiñón."},
            {"ねらい通り！", "赤い家でブロックをたたく前に押して狙ったアイテムを取る。Lはキノコ、Rはファイアフラワー、下は青こうら、上はマメキノコ。"},
            {"내가 고른 아이템!", "빨간 집에서 블록을 치기 전 버튼으로 아이템을 고르세요. L은 버섯, R은 파이어플라워, 아래는 파란등껍질, 위는 땅콩버섯입니다."},
            {"正合我意！", "在红色小屋中，敲砖块前按键获得指定道具。L为蘑菇，R为火之花，下为蓝色龟壳，上为迷你蘑菇。"});
        add({{PC_ACH_GREEN_HOUSE, nullptr}},
            {"Maison verte", "Termine un niveau avec 44, 55 ou 66 au compteur pour faire apparaître une maison de Toad verte."},
            {"Grünes Haus", "Beende einen Level mit 44, 55 oder 66 auf der Uhr, damit ein grünes Toad-Haus erscheint."},
            {"Casa verde", "Termina un livello con 44, 55 o 66 sul timer per far apparire una casa di Toad verde."},
            {"Casa verde", "Termina un nivel con 44, 55 o 66 en el contador para que aparezca una casa de Toad verde."},
            {"緑のキノピオの家", "残り時間の下2桁が44、55、66のどれかでゴールし、緑のキノピオの家を出す。"},
            {"초록 키노피오의 집", "남은 시간 끝 두 자리가 44, 55, 66일 때 골인해 초록 키노피오의 집을 여세요."},
            {"绿色奇诺比奥之家", "剩余时间末两位为44、55或66时到达终点，让绿色奇诺比奥之家出现。"});
        add({{PC_ACH_CARDS, nullptr}},
            {"Bowser en dernier", "Dans une maison verte, frappe tous les autres blocs avant de retourner la carte de Bowser."},
            {"Bowser zuletzt", "Triff im grünen Haus alle anderen Blöcke, bevor Bowsers Karte aufgedeckt wird."},
            {"Bowser per ultimo", "Nella casa verde colpisci tutti gli altri blocchi prima di scoprire la carta di Bowser."},
            {"Bowser para el final", "En una casa verde, golpea los demás bloques antes de destapar la carta de Bowser."},
            {"クッパは最後", "緑の家でほかのブロックを全部たたいてからクッパのカードをめくる。"},
            {"쿠파는 마지막에", "초록 집에서 나머지 블록을 모두 친 뒤 쿠파 카드를 뒤집으세요."},
            {"酷霸王留到最后", "在绿色小屋中，敲完其他所有砖块后再翻开酷霸王的牌。"});
        add({{PC_ACH_YELLOW_HOUSE, nullptr}},
            {"Maison orange", "Termine un niveau avec 77, 88 ou 99 au compteur pour faire apparaître une maison de Toad orange."},
            {"Oranges Haus", "Beende einen Level mit 77, 88 oder 99 auf der Uhr, damit ein oranges Toad-Haus erscheint."},
            {"Casa arancione", "Termina un livello con 77, 88 o 99 sul timer per far apparire una casa di Toad arancione."},
            {"Casa naranja", "Termina un nivel con 77, 88 o 99 en el contador para que aparezca una casa de Toad naranja."},
            {"オレンジのキノピオの家", "残り時間の下2桁が77、88、99のどれかでゴールし、オレンジのキノピオの家を出す。"},
            {"주황 키노피오의 집", "남은 시간 끝 두 자리가 77, 88, 99일 때 골인해 주황 키노피오의 집을 여세요."},
            {"橙色奇诺比奥之家", "剩余时间末两位为77、88或99时到达终点，让橙色奇诺比奥之家出现。"});
        add({{PC_ACH_MEGA_METER, nullptr}},
            {"Tout démolir", "Remplis la jauge de destruction avec Méga Mario."},
            {"Alles platt", "Fülle als Mega-Mario die Zerstörungsanzeige ganz."},
            {"Distruzione totale", "Riempi la barra della distruzione con Mega Mario."},
            {"Arrasa con todo", "Llena el medidor de destrucción con Mega Mario."},
            {"ぜんぶ壊せ！", "巨大マリオで破壊ゲージをいっぱいにする。"},
            {"다 부숴라!", "거대마리오로 파괴 게이지를 가득 채우세요."},
            {"大肆破坏！", "用巨大马力欧把破坏槽蓄满。"});
        add({{PC_ACH_LUIGI, nullptr}},
            {"L'autre frère", "Termine un niveau avec Luigi."},
            {"Der andere Bruder", "Schließe einen Level mit Luigi ab."},
            {"L'altro fratello", "Completa un livello con Luigi."},
            {"El otro hermano", "Completa un nivel con Luigi."},
            {"もうひとりの兄弟", "ルイージでコースをクリアする。"},
            {"또 한 명의 형제", "루이지로 코스를 클리어하세요."},
            {"另一位兄弟", "用路易吉通过一个关卡。"});
        add({{PC_ACH_CHALLENGE, nullptr}},
            {"Sans retour", "Termine un niveau en mode Défi secret."},
            {"Kein Zurück", "Beende einen Level im geheimen Herausforderungsmodus."},
            {"Senza ritorno", "Completa un livello nella modalità sfida segreta."},
            {"Sin vuelta atrás", "Completa un nivel en el modo desafío secreto."},
            {"後戻りなし", "ひみつのチャレンジモードでコースをクリアする。"},
            {"돌아갈 수 없어", "비밀 챌린지 모드에서 코스를 클리어하세요."},
            {"绝不回头", "在隐藏挑战模式中通过一个关卡。"});
        add({{PC_ACH_POLE_BROKEN, nullptr}},
            {"Ça tombe !", "Termine un niveau en renversant le mât avec Méga Mario."},
            {"Baum fällt!", "Beende einen Level, indem du als Mega-Mario die Fahnenstange umwirfst."},
            {"Cade l'asta!", "Termina un livello abbattendo l'asta con Mega Mario."},
            {"¡Abajo el mástil!", "Termina un nivel derribando el mástil con Mega Mario."},
            {"倒れるぞ！", "巨大マリオでゴールポールを倒してクリアする。"},
            {"쓰러진다!", "거대마리오로 깃대를 쓰러뜨리며 골인하세요."},
            {"要倒啦！", "用巨大马力欧撞倒旗杆过关。"});
        add({{PC_ACH_STAR_FINISH, nullptr}},
            {"Arrivée étoilée", "Termine un niveau sous l'effet d'une étoile d'invincibilité."},
            {"Glänzendes Ziel", "Erreiche das Ziel, solange dich ein Stern unverwundbar macht."},
            {"Arrivo stellare", "Termina un livello mentre la stella ti rende invincibile."},
            {"Final estelar", "Acaba un nivel mientras sigas bajo el efecto de una estrella."},
            {"無敵のゴール", "スーパースターで無敵のままゴールする。"},
            {"무적의 골인", "슈퍼스타로 무적인 상태에서 골인하세요."},
            {"无敌冲线", "在无敌星的效果消失前到达终点。"});
        add({{PC_ACH_COIN_BLOCK, nullptr}},
            {"Coups rapides", "Frappe un bloc à pièces jusqu'à en faire sortir un champignon."},
            {"Schnelle Treffer", "Triff einen Münzblock so oft, dass ein Pilz erscheint."},
            {"Colpi rapidi", "Colpisci un blocco di monete finché non esce un fungo."},
            {"Golpes rápidos", "Golpea un bloque de monedas hasta que salga un champiñón."},
            {"すばやく連打", "キノコが出るまでコインブロックをたたく。"},
            {"빠른 연타", "버섯이 나올 때까지 코인블록을 두드리세요."},
            {"快速连击", "连续敲金币砖块，直到出现蘑菇。"});
        add({{PC_ACH_RED_COINS, nullptr}},
            {"Huit en rouge", "Obtiens la récompense des huit pièces rouges."},
            {"Acht in Rot", "Hol dir die Belohnung für alle acht roten Münzen."},
            {"Otto in rosso", "Ottieni il premio per le otto monete rosse."},
            {"Ocho de color rojo", "Consigue la recompensa de las ocho monedas rojas."},
            {"赤いコイン8枚", "赤いコイン8枚を集めてごほうびをもらう。"},
            {"레드코인 8개", "레드코인 8개를 모아 보상을 받으세요."},
            {"八枚红金币", "集齐8枚红金币并获得奖励。"});
        add({{PC_ACH_BOWSER_FIRE, nullptr}},
            {"Bowser et les boules de feu", "Bats Bowser à coups de boules de feu."},
            {"Feuer gegen Bowser", "Besiege Bowser mit Feuerbällen."},
            {"Fuoco contro Bowser", "Sconfiggi Bowser con le palle di fuoco."},
            {"Fuego contra Bowser", "Derrota a Bowser con bolas de fuego."},
            {"炎でクッパ退治", "ファイアボールでクッパを倒す。"},
            {"불꽃으로 쿠파 격파", "파이어볼로 쿠파를 쓰러뜨리세요."},
            {"以火制敌", "用火球打败酷霸王。"});
        add({{PC_ACH_BOWSER_SHELL, nullptr}},
            {"Bowser et la carapace bleue", "Bats Bowser avec la carapace bleue."},
            {"Panzer gegen Bowser", "Besiege Bowser mit dem blauen Panzer."},
            {"Il guscio blu contro Bowser", "Sconfiggi Bowser con il guscio blu."},
            {"Caparazón azul contra Bowser", "Derrota a Bowser con el caparazón azul."},
            {"青こうらでクッパ退治", "青こうらでクッパを倒す。"},
            {"파란등껍질로 쿠파 격파", "파란등껍질로 쿠파를 쓰러뜨리세요."},
            {"龟壳出击", "用蓝色龟壳打败酷霸王。"});
        add({{PC_ACH_BOWSER_MEGA, nullptr}},
            {"Méga Mario contre Bowser", "Bats Bowser avec Méga Mario."},
            {"Mega-Mario gegen Bowser", "Besiege Bowser als Mega-Mario."},
            {"Mega Mario contro Bowser", "Sconfiggi Bowser con Mega Mario."},
            {"Mega Mario contra Bowser", "Derrota a Bowser con Mega Mario."},
            {"巨大マリオ対クッパ", "巨大マリオでクッパを倒す。"},
            {"거대마리오 VS 쿠파", "거대마리오로 쿠파를 쓰러뜨리세요."},
            {"巨大马力欧对酷霸王", "用巨大马力欧打败酷霸王。"});
        add({{PC_ACH_MINI_BOWSER, "1"}, {PC_ACH_MINI_MUMMIPOKEY, "2"}, {PC_ACH_MINI_CHEEPSKIPPER, "3"},
              {PC_ACH_MINI_MEGA_GOOMBA, "4"}, {PC_ACH_MINI_PETEY, "5"}, {PC_ACH_MINI_MONTY_TANK, "6"},
              {PC_ACH_MINI_LAKITHUNDER, "7"}},
            {"Mini Mario contre le boss du monde {n}", "Bats le boss du monde {n} avec Mini Mario."},
            {"Mini-Mario gegen den Boss in Welt {n}", "Besiege den Boss in Welt {n} als Mini-Mario."},
            {"Mini Mario contro il boss del mondo {n}", "Sconfiggi il boss del mondo {n} con Mini Mario."},
            {"Mini Mario contra el jefe del mundo {n}", "Derrota al jefe del mundo {n} con Mini Mario."},
            {"マメマリオ対ワールド{n}のボス", "マメマリオでワールド{n}のボスを倒す。"},
            {"땅콩마리오 VS 월드 {n} 보스", "땅콩마리오로 월드 {n}의 보스를 쓰러뜨리세요."},
            {"迷你马力欧对世界{n}首领", "用迷你马力欧打败世界{n}的首领。"});
        add({{PC_ACH_MINI_FINAL, nullptr}},
            {"Mini Mario contre père et fils", "Bats Bowser Jr. et Bowser géant avec Mini Mario."},
            {"Mini-Mario gegen Vater und Sohn", "Besiege Bowser Jr. und den riesigen Bowser als Mini-Mario."},
            {"Mini Mario contro padre e figlio", "Sconfiggi Bowser Jr. e Bowser gigante con Mini Mario."},
            {"Mini Mario contra padre e hijo", "Derrota a Bowsy y a Bowser gigante con Mini Mario."},
            {"マメマリオ対クッパ親子", "マメマリオでクッパJr.と巨大クッパを倒す。"},
            {"땅콩마리오 VS 쿠파 부자", "땅콩마리오로 쿠파주니어와 거대쿠파를 쓰러뜨리세요."},
            {"迷你马力欧对酷霸王父子", "用迷你马力欧打败酷霸王Jr.和巨大酷霸王。"});
        add({{PC_ACH_SECRET_2_1, "2-1"}, {PC_ACH_SECRET_3_A, "3-A"}, {PC_ACH_SECRET_4_4, "4-4"},
              {PC_ACH_SECRET_5_3, "5-3"}, {PC_ACH_SECRET_6_1, "6-1"}, {PC_ACH_SECRET_8_2, "8-2"}},
            {"Salle secrète du niveau {n}", "Trouve la salle secrète du niveau {n}."},
            {"Geheimraum in {n}", "Finde den geheimen Raum in {n}."},
            {"Stanza segreta del livello {n}", "Trova la stanza segreta nel livello {n}."},
            {"Sala secreta del nivel {n}", "Encuentra la sala secreta del nivel {n}."},
            {"{n}の隠し部屋", "{n}の隠し部屋を見つける。"},
            {"{n}의 숨겨진 방", "{n}에서 숨겨진 방을 찾으세요."},
            {"{n}的隐藏房间", "在{n}找到隐藏房间。"});
        add({{PC_ACH_BEACH, nullptr}},
            {"Détour par la plage", "Au niveau 3-A, fais un détour par la petite plage et ramasse des pièces."},
            {"Abstecher zum Strand", "Besuche den kleinen Strand in 3-A und sammle dort Münzen."},
            {"Una gita in spiaggia", "Visita la spiaggetta di 3-A e raccogli delle monete."},
            {"Un día de playa", "Visita la pequeña playa de 3-A y recoge monedas allí."},
            {"浜辺に寄り道", "3-Aで小さな浜辺に寄ってコインを集める。"},
            {"해변으로 돌아가기", "3-A에서 작은 해변에 들러 코인을 모으세요."},
            {"海滩小憩", "在3-A绕到小海滩上收集金币。"});
        add({{PC_ACH_CEILING, nullptr}},
            {"Sur le toit", "Passe au-dessus du plafond du niveau 5-2 et ramasse les pièces."},
            {"Auf dem Dach", "Gelange in 5-2 über die Decke und sammle dort die Münzen."},
            {"Sul tetto", "Supera il soffitto nel livello 5-2 e raccogli le monete."},
            {"En el tejado", "Sube por encima del techo de 5-2 y recoge las monedas."},
            {"天井の上", "5-2で天井の上に登ってコインを集める。"},
            {"천장 위에서", "5-2에서 천장 위로 올라가 코인을 모으세요."},
            {"天花板上", "在5-2爬到天花板上方收集金币。"});
        add({{PC_ACH_SQUEEZE, nullptr}},
            {"Attention à la tête", "Dans le château du monde 1, passe sous le plafond mobile en un seul aller-retour."},
            {"Kopf einziehen", "Passiere die bewegliche Decke in der Burg von Welt 1, während sie einmal sinkt und steigt."},
            {"Occhio alla testa", "Nel castello del mondo 1, supera il soffitto mobile in una sola discesa e risalita."},
            {"Cuidado con la cabeza", "En el castillo del mundo 1, supera el techo móvil en una sola bajada y subida."},
            {"頭上注意", "ワールド1の城で動く天井が1往復する間に下を通り抜ける。"},
            {"머리 조심", "월드 1의 성에서 천장이 한 번 왕복하는 동안 그 아래를 통과하세요."},
            {"当心头顶", "在世界1的城堡里，趁天花板往返一次的时间从下方穿过。"});
        add({{PC_ACH_SHELL_COINS, nullptr}},
            {"Longue glissade", "Ramasse 50 pièces au niveau 2-1 en une seule glissade en carapace."},
            {"Lange Rutschpartie", "Sammle in 2-1 bei einer einzigen Panzerrutschpartie 50 Münzen."},
            {"Una lunga scivolata", "Raccogli 50 monete in 2-1 in una sola scivolata nel guscio."},
            {"Un largo deslizamiento", "Recoge 50 monedas en 2-1 deslizándote una sola vez con el caparazón."},
            {"こうらですべろ！", "2-1で一度のこうらダッシュでコインを50枚集める。"},
            {"등껍질 슬라이딩", "2-1에서 한 번의 등껍질 대시로 코인 50개를 모으세요."},
            {"龟壳滑行", "在2-1用龟壳一次滑行收集50枚金币。"});
        add({{PC_ACH_DRY_FEET, nullptr}},
            {"Les pieds au sec", "Parcours tout le niveau 3-C avec Mini Mario sans toucher l'eau ni prendre de pièce."},
            {"Trockene Füße", "Schaffe 3-C von Anfang an als Mini-Mario, ohne das Wasser zu berühren oder Münzen zu sammeln."},
            {"Piedi asciutti", "Completa tutto il livello 3-C con Mini Mario senza toccare l'acqua né raccogliere monete."},
            {"Pies secos", "Completa todo el nivel 3-C con Mini Mario sin tocar el agua ni recoger monedas."},
            {"ぬれずにゴール", "マメマリオで水に触れずコインも取らずに3-Cを走破する。"},
            {"물 한 방울 안 묻히고", "땅콩마리오로 물에 닿거나 코인을 얻지 않고 3-C를 완주하세요."},
            {"滴水不沾", "用迷你马力欧通过3-C，全程不碰水也不捡金币。"});
        add({{PC_ACH_OFF_THE_GRASS, nullptr}},
            {"Pelouse interdite", "Depuis le début du niveau 4-A, atterris sur le tuyau vert final sans toucher l'herbe après ton premier saut."},
            {"Rasen betreten verboten", "Starte in 4-A und lande auf der grünen Röhre am Ende, ohne nach dem ersten Sprung Gras zu berühren."},
            {"Vietato calpestare l'erba", "Dall'inizio di 4-A atterra sul tubo verde finale senza toccare l'erba dopo il primo salto."},
            {"Prohibido pisar el césped", "Desde el inicio de 4-A, aterriza en la tubería verde final sin tocar la hierba tras el primer salto."},
            {"芝生に入らないで", "4-Aの最初のジャンプから草地に触れずに最後の緑の土管に着地する。"},
            {"잔디를 밟지 마세요", "4-A 첫 점프 후 잔디를 밟지 않고 마지막 초록 토관 위에 착지하세요."},
            {"勿踩草地", "在4-A第一次起跳后不碰草地，落在最后的绿色水管上。"});
        add({{PC_ACH_TOWER_COINS, nullptr}},
            {"Trésor de la tour", "Ramasse 85 pièces dans la tour du monde 5."},
            {"Turmschatz", "Sammle im Turm von Welt 5 85 Münzen."},
            {"Tesoro nella torre", "Raccogli 85 monete nella torre del mondo 5."},
            {"Tesoro en la torre", "Recoge 85 monedas en la torre del mundo 5."},
            {"塔のお宝", "ワールド5の塔でコインを85枚集める。"},
            {"탑의 보물", "월드 5의 탑에서 코인 85개를 모으세요."},
            {"塔中宝藏", "在世界5的高塔里收集85枚金币。"});
        add({{PC_ACH_SKY_COINS, nullptr}},
            {"Musique céleste", "Ramasse 60 pièces dans la zone secrète du ciel au niveau 6-2."},
            {"Himmelsmusik", "Sammle in 6-2 im geheimen Himmelsbereich 60 Münzen."},
            {"Musica nel cielo", "Raccogli 60 monete nella zona segreta in cielo di 6-2."},
            {"Música celestial", "Recoge 60 monedas en la zona secreta del cielo de 6-2."},
            {"空のメロディー", "6-2の空の隠しエリアでコインを60枚集める。"},
            {"하늘의 멜로디", "6-2의 하늘 비밀 구역에서 코인 60개를 모으세요."},
            {"天空之歌", "在6-2的空中隐藏区域收集60枚金币。"});
        add({{PC_ACH_BACK_ROOM, nullptr}},
            {"Terre ferme", "Depuis l'entrée du château du monde 6, rejoins la salle du fond sans monter sur une plateforme mobile ni devenir Mini Mario."},
            {"Fester Boden", "Erreiche vom Eingang der Burg in Welt 6 den hinteren Raum, ohne bewegliche Plattformen zu betreten oder Mini-Mario zu sein."},
            {"Terraferma", "Dall'ingresso del castello del mondo 6 raggiungi la stanza sul retro senza salire sulle piattaforme mobili né usare Mini Mario."},
            {"Tierra firme", "Desde la entrada del castillo del mundo 6, llega a la sala del fondo sin pisar plataformas móviles ni ser Mini Mario."},
            {"動かない足場", "ワールド6の城の入口から動く足場に乗らずマメマリオにもならずに奥の部屋へ行く。"},
            {"단단한 땅", "월드 6의 성 입구에서 움직이는 발판을 타거나 땅콩마리오가 되지 않고 안쪽 방에 도착하세요."},
            {"脚踏实地", "从世界6的城堡入口走到深处房间，途中不踩移动平台，也不变成迷你马力欧。"});
        add({{PC_ACH_WIGGLER_COINS, nullptr}},
            {"Wiggler Express", "Ramasse 400 pièces sur le dos du Wiggler géant au niveau 7-3."},
            {"Wiggler-Express", "Sammle in 7-3 auf dem Rücken des riesigen Wigglers 400 Münzen."},
            {"Wiggler Express", "Raccogli 400 monete sul dorso del Torcibruco gigante in 7-3."},
            {"Floruga exprés", "Recoge 400 monedas a lomos de la Floruga gigante en 7-3."},
            {"ハナチャン特急", "7-3で巨大ハナチャンの背中に乗ってコインを400枚集める。"},
            {"꽃충이 특급", "7-3에서 거대꽃충이 등에 타고 코인 400개를 모으세요."},
            {"花之子快车", "在7-3骑在巨大花之子的背上收集400枚金币。"});
        add({{PC_ACH_MONEYBAG, nullptr}},
            {"Argent bien gagné", "Bats un sac de pièces et obtiens une vie supplémentaire."},
            {"Hart verdient", "Besiege einen Geldsack und erhalte dafür ein Extraleben."},
            {"Soldi ben guadagnati", "Sconfiggi un sacco di monete e ottieni una vita extra."},
            {"Dinero bien ganado", "Derrota a una bolsa de monedas y consigue una vida extra."},
            {"お得なコイン", "コインを入れた袋を倒して1UPする。"},
            {"값진 보상", "코인 주머니를 쓰러뜨리고 1UP을 얻으세요."},
            {"辛苦有回报", "打败金币袋，获得一次额外生命。"});
        add({{PC_ACH_SLALOM_GOAL, nullptr}},
            {"Slalom boule de neige", "Franchis la ligne d'arrivée du slalom."},
            {"Schneeballslalom", "Erreiche das Ziel beim Schneeballslalom."},
            {"Slalom sulla neve", "Raggiungi il traguardo nello slalom con la palla di neve."},
            {"Eslalon en la nieve", "Llega a la meta en el eslalon con la bola de nieve."},
            {"ゆきだるま ころがし", "ゆきだるま ころがしでゴールする。"},
            {"눈사람 굴리기", "눈사람 굴리기에서 결승선을 통과하세요."},
            {"滚雪球", "在滚雪球中冲过终点。"});
        add({{PC_ACH_SLALOM_ROW, nullptr}},
            {"Trois slaloms de suite", "Franchis trois fois de suite la ligne d'arrivée du slalom boule de neige."},
            {"Drei Slalomläufe in Folge", "Erreiche beim Schneeballslalom dreimal hintereinander das Ziel."},
            {"Tre slalom di fila", "Taglia il traguardo dello slalom sulla neve tre volte di fila."},
            {"Tres eslálones seguidos", "Llega a la meta tres veces seguidas en el eslalon con la bola de nieve."},
            {"3回連続ゴール", "ゆきだるま ころがしで3回連続ゴールする。"},
            {"3연속 골인", "눈사람 굴리기에서 3번 연속 골인하세요."},
            {"连续三次冲线", "在滚雪球中连续3次冲过终点。"});
        add({{PC_ACH_LAKITU_11, "11"}, {PC_ACH_LAKITU_22, "22"}},
            {"Les {n} lancers de Lakitu", "Envoie {n} œufs de Hériss dans les tuyaux avec Lakitu."},
            {"Lakitus {n} Würfe", "Wirf mit Lakitu {n} Stachi-Eier in die Röhren."},
            {"I {n} lanci di Lakitu", "Lancia {n} uova di Koopistrice nei tubi con Lakitu."},
            {"Los {n} lanzamientos de Lakitu", "Lanza {n} huevos de Pinchón a las tuberías con Lakitu."},
            {"たまいれパチンコ ({n})", "たまいれパチンコで土管にパイポを{n}個入れる。"},
            {"가시돌이알 {n}개", "새총으로 가시돌이알 넣기에서 토관에 알을 {n}개 넣으세요."},
            {"弹弓投篮 ({n})", "在弹弓投篮中将{n}个刺蛋射进水管。"});
        add({{PC_ACH_BALLOON_GOAL, nullptr}},
            {"Course en ballon", "Rejoins le dirigeable dans la course en ballon."},
            {"Ballonrennen", "Erreiche beim Ballonrennen das Luftschiff."},
            {"Gara in mongolfiera", "Raggiungi la nave volante nella gara in mongolfiera."},
            {"Carrera de globos", "Alcanza la aeronave en la carrera de globos."},
            {"バルーン・レーシング", "バルーン・レーシングで飛行船までたどり着く。"},
            {"풍선 경주", "풍선 경주에서 비행선까지 올라가세요."},
            {"气球竞速", "在气球竞速中抵达飞艇。"});
        add({{PC_ACH_WANTED_30, nullptr}},
            {"Avis de recherche", "Termine le niveau 30 de l'avis de recherche."},
            {"Gesucht!", "Schließe bei der Fahndung Level 30 ab."},
            {"Ricercato!", "Supera il livello 30 nella caccia al ricercato."},
            {"¡Se busca!", "Supera el nivel 30 en la búsqueda del fugitivo."},
            {"あいつをさがせ！", "あいつをさがせ！でレベル30をクリアする。"},
            {"이 녀석을 찾아라!", "이 녀석을 찾아라!에서 레벨 30을 클리어하세요."},
            {"寻人", "通过寻人的第30关。"});
        add({{PC_ACH_WANTED_TIME, nullptr}},
            {"Recherche express", "Atteins 50 secondes au compteur dans l'avis de recherche."},
            {"Schnelle Fahndung", "Bringe die Uhr bei der Fahndung auf 50 Sekunden."},
            {"Ricerca lampo", "Porta il tempo a 50 secondi nella caccia al ricercato."},
            {"Búsqueda relámpago", "Consigue 50 segundos en el contador durante la búsqueda del fugitivo."},
            {"早わざの捜索", "あいつをさがせ！で残り時間を50秒にする。"},
            {"번개 같은 수색", "이 녀석을 찾아라!에서 남은 시간을 50초로 만드세요."},
            {"眼疾手快", "在寻人中把剩余时间增加到50秒。"});
        add({{PC_ACH_WIGGLER_20, nullptr}},
            {"Le bon Wiggler", "Termine le niveau 20 du jeu des Wiggler."},
            {"Der richtige Wiggler", "Schließe im Wiggler-Suchspiel Level 20 ab."},
            {"Il Torcibruco giusto", "Supera il livello 20 nel gioco dei Torcibruchi."},
            {"La Floruga correcta", "Supera el nivel 20 del juego de las Florugas."},
            {"ハナチャンをさがせ", "ハナチャンをさがせでレベル20をクリアする。"},
            {"꽃충이를 찾아라!", "꽃충이를 찾아라!에서 레벨 20을 클리어하세요."},
            {"寻找花之子", "通过寻找花之子的第20关。"});
        add({{PC_ACH_WIGGLER_TIME, nullptr}},
            {"Wiggler chrono", "Atteins 50 secondes au compteur dans le jeu des Wiggler."},
            {"Wiggler auf Zeit", "Bringe die Uhr im Wiggler-Suchspiel auf 50 Sekunden."},
            {"Torcibruco a tempo", "Porta il tempo a 50 secondi nel gioco dei Torcibruchi."},
            {"Florugas contrarreloj", "Consigue 50 segundos en el contador del juego de las Florugas."},
            {"すばやく発見", "ハナチャンをさがせで残り時間を50秒にする。"},
            {"재빠른 발견", "꽃충이를 찾아라!에서 남은 시간을 50초로 만드세요."},
            {"火眼金睛", "在寻找花之子中把剩余时间增加到50秒。"});
        add({{PC_ACH_BOO_5, "5"}, {PC_ACH_BOO_11, "11"}},
            {"Les Boos cachés ({n})", "Termine le niveau {n} du cache-cache avec les Boos."},
            {"Versteckte Buu Huus ({n})", "Schließe beim Versteckspiel mit den Buu Huus Level {n} ab."},
            {"Boo nascosti ({n})", "Supera il livello {n} a nascondino con i Boo."},
            {"Boos escondidos ({n})", "Supera el nivel {n} del escondite con los Boos."},
            {"テレサをさがせ ({n})", "テレサのくらやみスクラッチでレベル{n}をクリアする。"},
            {"부끄부끄 찾기 ({n})", "어둠 속의 부끄부끄 찾기에서 레벨 {n}을 클리어하세요."},
            {"和嘘嘘鬼躲猫猫 ({n})", "通过和嘘嘘鬼躲猫猫的第{n}关。"});
        add({{PC_ACH_PANEL_11, "11"}, {PC_ACH_PANEL_22, "22"}},
            {"Puzzle ({n})", "Termine le niveau {n} du puzzle à panneaux."},
            {"Bilderrätsel ({n})", "Schließe beim Bilderrätsel Level {n} ab."},
            {"Rompicapo ({n})", "Supera il livello {n} del rompicapo a pannelli."},
            {"Puzle ({n})", "Supera el nivel {n} del puzle de paneles."},
            {"パズルパネル ({n})", "パズルパネルでレベル{n}をクリアする。"},
            {"패널 퍼즐 ({n})", "패널 퍼즐에서 레벨 {n}을 클리어하세요."},
            {"谜题面板 ({n})", "通过谜题面板的第{n}关。"});
        add({{PC_ACH_COINCENTRATION_22, "22"}, {PC_ACH_COINCENTRATION_33, "33"}},
            {"{n} pièces cachées", "Retrouve {n} pièces dans le jeu des pièces cachées."},
            {"{n} versteckte Münzen", "Finde {n} Münzen beim Münzsuchspiel."},
            {"{n} monete nascoste", "Trova {n} monete nel gioco delle monete nascoste."},
            {"{n} monedas ocultas", "Encuentra {n} monedas en el juego de las monedas ocultas."},
            {"隠れたコイン{n}枚", "ワリオのコインゲームでコインを{n}枚見つける。"},
            {"숨겨진 코인 {n}개", "와리오의 코인 게임에서 코인 {n}개를 찾으세요."},
            {"隐藏的{n}枚金币", "在吃金币中找到{n}枚金币。"});
        add({{PC_ACH_MEMORY_55, nullptr}},
            {"Mémoire en or", "Possède 55 pièces dans le jeu de mémoire."},
            {"Goldenes Gedächtnis", "Besitze 55 Münzen beim Gedächtnisspiel."},
            {"Memoria d'oro", "Possiedi 55 monete nel gioco di memoria."},
            {"Memoria de oro", "Acumula 55 monedas en el juego de memoria."},
            {"黄金の記憶力", "ルイージのしんけいすいじゃくで手持ちのコインを55枚にする。"},
            {"황금 기억력", "루이지의 같은 그림 찾기에서 코인 55개를 보유하세요."},
            {"黄金记忆", "在记忆测试中持有55枚金币。"});
        add({{PC_ACH_MEMORY_15, nullptr}},
            {"Une mémoire sans faille", "Termine le niveau 15 du jeu de mémoire."},
            {"Gutes Gedächtnis", "Schließe beim Gedächtnisspiel Level 15 ab."},
            {"Memoria infallibile", "Supera il livello 15 del gioco di memoria."},
            {"Memoria infalible", "Supera el nivel 15 del juego de memoria."},
            {"完ぺきな記憶力", "ルイージのしんけいすいじゃくでレベル15をクリアする。"},
            {"완벽한 기억력", "루이지의 같은 그림 찾기에서 레벨 15를 클리어하세요."},
            {"过目不忘", "通过记忆测试的第15关。"});
        add({{PC_ACH_POKER_44, "44"}, {PC_ACH_POKER_444, "444"}},
            {"Poker à {n} pièces", "Possède {n} pièces au poker illustré."},
            {"{n} Münzen beim Poker", "Besitze {n} Münzen beim Bilderpoker."},
            {"Poker da {n} monete", "Possiedi {n} monete al poker con le figure."},
            {"Póquer de {n} monedas", "Acumula {n} monedas en el póquer de dibujos."},
            {"ポーカーで{n}枚", "ルイージのえあわせポーカーで手持ちのコインを{n}枚にする。"},
            {"포커로 코인 {n}개", "루이지의 그림 포커에서 코인 {n}개를 보유하세요."},
            {"扑克赢家 ({n})", "在路易吉扑克中持有{n}枚金币。"});
        add({{PC_ACH_PAIR_ROW, nullptr}},
            {"Trois tables de suite", "Vide la table trois fois de suite dans le jeu des paires."},
            {"Dreimal abgeräumt", "Räume beim Paarspiel dreimal in Folge den Tisch ab."},
            {"Tre tavoli di fila", "Libera il tavolo tre volte di fila nel gioco delle coppie."},
            {"Tres mesas seguidas", "Despeja la mesa tres veces seguidas en el juego de parejas."},
            {"3回連続で全消し", "ルイージ・カルロで3回連続すべてのカードを消す。"},
            {"3연속 싹쓸이", "루이지의 그림 없애기에서 3번 연속 모든 카드를 없애세요."},
            {"连清三局", "在连连看中连续3局清除所有牌。"});
        add({{PC_ACH_PAIR_99, nullptr}},
            {"Des paires en or", "Possède 99 pièces dans le jeu des paires."},
            {"Goldene Paare", "Besitze 99 Münzen beim Paarspiel."},
            {"Coppie d'oro", "Possiedi 99 monete nel gioco delle coppie."},
            {"Parejas de oro", "Acumula 99 monedas en el juego de parejas."},
            {"ペアで大もうけ", "ルイージ・カルロで手持ちのコインを99枚にする。"},
            {"짝을 찾아 부자 되기", "루이지의 그림 없애기에서 코인 99개를 보유하세요."},
            {"配对高手", "在连连看中持有99枚金币。"});
        add({{PC_ACH_DANGER_1111, "1111"}, {PC_ACH_DANGER_4444, "4444"}},
            {"Danger, Bob-omb ! ({n})", "Marque {n} points dans « Danger, Bob-omb ! »."},
            {"Vorsicht, Bob-omb! ({n})", "Erziele {n} Punkte bei «Vorsicht, Bob-omb!»."},
            {"Pericolo Bob-omba ({n})", "Totalizza {n} punti in «Pericolo Bob-omba»."},
            {"¡Peligro, Bob-omb! ({n})", "Consigue {n} puntos en «¡Peligro, Bob-omb!»."},
            {"あやうし！ボムへい ({n})", "あやうし！ボムへいで{n}点を取る。"},
            {"위기일발! 폭탄병 ({n})", "위기일발! 폭탄병에서 {n}점을 얻으세요."},
            {"炸弹兵快跑！ ({n})", "在《炸弹兵快跑！》中获得{n}分。"});
        add({{PC_ACH_MONTY_44, "44"}, {PC_ACH_MONTY_77, "77"}},
            {"Chasse aux taupes ({n})", "Marque {n} points dans « Chasse aux taupes »."},
            {"Maulwurfjagd ({n})", "Erziele {n} Punkte bei «Maulwurfjagd»."},
            {"Caccia alle talpe ({n})", "Totalizza {n} punti in «Caccia alle talpe»."},
            {"Caza de topos ({n})", "Consigue {n} puntos en «Caza de topos»."},
            {"ボコボコもぐらたたき ({n})", "ボコボコもぐらたたきで{n}点を取る。"},
            {"우당탕 두더지 잡기 ({n})", "우당탕 두더지 잡기에서 {n}점을 얻으세요."},
            {"棒打鼹鼠 ({n})", "在《棒打鼹鼠》中获得{n}分。"});
        add({{PC_ACH_SLIDES_10, "10"}, {PC_ACH_SLIDES_30, "30"}},
            {"Glissades de Mario ({n})", "Marque {n} points dans « Glissades de Mario »."},
            {"Marios Rutschen ({n})", "Erziele {n} Punkte bei «Marios Rutschen»."},
            {"Gli scivoli di Mario ({n})", "Totalizza {n} punti in «Gli scivoli di Mario»."},
            {"Toboganes de Mario ({n})", "Consigue {n} puntos en «Toboganes de Mario»."},
            {"アミダス ({n})", "アミダスで{n}点を取る。"},
            {"사다리 타기 ({n})", "사다리 타기에서 {n}점을 얻으세요."},
            {"马力欧滑行 ({n})", "在《马力欧滑行》中获得{n}分。"});
        add({{PC_ACH_SORT_40, "40"}, {PC_ACH_SORT_120, "120"}},
            {"Tri des Bob-ombs ({n})", "Marque {n} points dans « Tri des Bob-ombs »."},
            {"Bob-ombs sortieren ({n})", "Erziele {n} Punkte bei «Bob-ombs sortieren»."},
            {"Smista le Bob-ombe ({n})", "Totalizza {n} punti in «Smista le Bob-ombe»."},
            {"Clasifica los Bob-ombs ({n})", "Consigue {n} puntos en «Clasifica los Bob-ombs»."},
            {"ボムへいをわけろ！ ({n})", "ボムへいをわけろ！で{n}点を取る。"},
            {"폭탄병을 나눠라! ({n})", "폭탄병을 나눠라!에서 {n}점을 얻으세요."},
            {"炸弹兵回营 ({n})", "在《炸弹兵回营》中获得{n}分。"});
        add({{PC_ACH_BOUNCE_30, "30"}, {PC_ACH_BOUNCE_80, "80"}},
            {"Rebonds et cascades ({n})", "Marque {n} points dans « Rebonds et cascades »."},
            {"Hüpfen und Stampfen ({n})", "Erziele {n} Punkte bei «Hüpfen und Stampfen»."},
            {"Salti e rimbalzi ({n})", "Totalizza {n} punti in «Salti e rimbalzi»."},
            {"Saltos y rebotes ({n})", "Consigue {n} puntos en «Saltos y rebotes»."},
            {"スーパージャンピングマリオ ({n})", "スーパージャンピングマリオで{n}点を取る。"},
            {"슈퍼 점핑 마리오 ({n})", "슈퍼 점핑 마리오에서 {n}점을 얻으세요."},
            {"超级马力欧跳跃 ({n})", "在《超级马力欧跳跃》中获得{n}分。"});
        add({{PC_ACH_SQUAD_20000, "20000"}, {PC_ACH_SQUAD_50000, "50000"}},
            {"Escadron Bob-omb ({n})", "Marque {n} points dans « Escadron Bob-omb »."},
            {"Bob-omb-Geschwader ({n})", "Erziele {n} Punkte bei «Bob-omb-Geschwader»."},
            {"Squadrone Bob-omba ({n})", "Totalizza {n} punti in «Squadrone Bob-omba»."},
            {"Escuadrón Bob-omb ({n})", "Consigue {n} puntos en «Escuadrón Bob-omb»."},
            {"ボムへい・パチンコ ({n})", "ボムへい・パチンコで{n}点を取る。"},
            {"폭탄병 격추왕 ({n})", "폭탄병 격추왕에서 {n}점을 얻으세요."},
            {"炸弹兵空降部队 ({n})", "在《炸弹兵空降部队》中获得{n}分。"});
        add({{PC_ACH_TRAMPOLINE_10, "10"}, {PC_ACH_TRAMPOLINE_40, "40"}},
            {"Trampolines ({n})", "Marque {n} points dans « Trampolines »."},
            {"Trampolinspringen ({n})", "Erziele {n} Punkte bei «Trampolinspringen»."},
            {"Trampolini ({n})", "Totalizza {n} punti in «Trampolini»."},
            {"Trampolines ({n})", "Consigue {n} puntos en «Trampolines»."},
            {"トランポリンマリオ ({n})", "トランポリンマリオで{n}点を取る。"},
            {"텀블링 마리오 ({n})", "텀블링 마리오에서 {n}점을 얻으세요."},
            {"马力欧蹦床 ({n})", "在《马力欧蹦床》中获得{n}分。"});
        add({{PC_ACH_MINI_DRY_BOWSER, nullptr}},
            {"Mini Mario contre Bowser Skelet", "Bats Bowser Skelet avec Mini Mario."},
            {"Mini-Mario gegen Knochen-Bowser", "Besiege Knochen-Bowser als Mini-Mario."},
            {"Mini Mario contro Skelobowser", "Sconfiggi Skelobowser con Mini Mario."},
            {"Mini Mario contra Bowsitos", "Derrota a Bowsitos con Mini Mario."},
            {"マメマリオ対ほねクッパ", "マメマリオでほねクッパを倒す。"},
            {"땅콩마리오 VS 좀비쿠파", "땅콩마리오로 좀비쿠파를 쓰러뜨리세요."},
            {"迷你马力欧对枯骨酷霸王", "用迷你马力欧打败枯骨酷霸王。"});
        return out;
    }();
    return entries;
}

std::string Format(std::string text, const char* number)
{
    const auto at = text.find("{n}");
    if (number && at != std::string::npos) text.replace(at, 3, number);
    return text;
}
} // namespace

AwardText MenuText::Award(int id) const
{
    if (locale != cartridge::Locale::English)
    {
        const auto& entry = Catalog().at(id);
        const auto& copy = entry.text[int(locale) - 1];
        if (copy.title && copy.description)
            return {Format(copy.title, entry.number), Format(copy.description, entry.number)};
    }
    return {achievements::Title(id), achievements::Text(id)};
}
} // namespace ui
