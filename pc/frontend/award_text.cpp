// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu_text.h"

#include <array>
#include <utility>
#include "PC/Achievements.hpp"
#include "achievements.h"
#include "rom_info.h"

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
    Copy text[std::size(cartridge::kLanguages) - 1];
    const char* number;
};

// Keep translations tied to the game's achievement IDs. Similar goals share
// one set of messages with a world, level or target number substituted for {n}.
const auto& Catalog()
{
    static const auto entries = [] {
        std::array<Entry, PC_ACHIEVEMENT_COUNT> out{};
        using Goal = std::pair<int, const char*>;
        const auto add = [&](std::initializer_list<Goal> goals, Copy fr, Copy de, Copy it, Copy es) {
            for (auto [id, number] : goals) out[id] = {{fr, de, it, es}, number};
        };
        add({{PC_ACH_W1_TOWER, "1"}, {PC_ACH_W2_TOWER, "2"}, {PC_ACH_W3_TOWER, "3"},
              {PC_ACH_W4_TOWER, "4"}, {PC_ACH_W5_TOWER, "5"}, {PC_ACH_W6_TOWER, "6-1"},
              {PC_ACH_W6_TOWER_2, "6-2"}, {PC_ACH_W7_TOWER, "7"}, {PC_ACH_W8_TOWER, "8-1"},
              {PC_ACH_W8_TOWER_2, "8-2"}},
            {"Petite taille, grande tour ({n})", "Entre dans la tour en petit et bats Bowser Jr. au sommet sans grandir ni perdre de vie."},
            {"Klein im Turm ({n})", "Betritt den Turm in kleiner Form und besiege Bowser Jr. an der Spitze, ohne zu wachsen oder ein Leben zu verlieren."},
            {"Piccolo nella torre ({n})", "Entra nella torre in forma piccola e sconfiggi Bowser Jr. in cima senza crescere né perdere vite."},
            {"Pequeño en la torre ({n})", "Entra en la torre en forma pequeña y derrota a Bowsy en lo alto sin crecer ni perder vidas."});
        add({{PC_ACH_W1_CASTLE, "1"}, {PC_ACH_W2_CASTLE, "2"}, {PC_ACH_W3_CASTLE, "3"},
              {PC_ACH_W4_CASTLE, "4"}, {PC_ACH_W5_CASTLE, "5"}, {PC_ACH_W6_CASTLE, "6"},
              {PC_ACH_W7_CASTLE, "7"}},
            {"Château du monde {n}", "Termine le château du monde {n}."},
            {"Burg in Welt {n}", "Schließe die Burg in Welt {n} ab."},
            {"Castello del mondo {n}", "Completa il castello del mondo {n}."},
            {"Castillo del mundo {n}", "Completa el castillo del mundo {n}."});
        add({{PC_ACH_W8_CASTLE, nullptr}},
            {"Château de Bowser", "Termine le château de Bowser dans le monde 8."},
            {"Bowsers Burg", "Schließe Bowsers Burg in Welt 8 ab."},
            {"Castello di Bowser", "Completa il castello di Bowser nel mondo 8."},
            {"Castillo de Bowser", "Completa el castillo de Bowser en el mundo 8."});
        add({{PC_ACH_W1_COINS, "1"}, {PC_ACH_W2_COINS, "2"}, {PC_ACH_W3_COINS, "3"},
              {PC_ACH_W4_COINS, "4"}, {PC_ACH_W5_COINS, "5"}, {PC_ACH_W6_COINS, "6"},
              {PC_ACH_W7_COINS, "7"}, {PC_ACH_W8_COINS, "8"}},
            {"Pièces étoile du monde {n}", "Ramasse toutes les pièces étoile du monde {n}."},
            {"Sternenmünzen in Welt {n}", "Sammle alle Sternenmünzen in Welt {n}."},
            {"Monete Stella del mondo {n}", "Raccogli tutte le monete Stella del mondo {n}."},
            {"Monedas estrella del mundo {n}", "Consigue todas las monedas estrella del mundo {n}."});
        add({{PC_ACH_W1_POLES, "1"}, {PC_ACH_W2_POLES, "2"}, {PC_ACH_W3_POLES, "3"},
              {PC_ACH_W4_POLES, "4"}, {PC_ACH_W5_POLES, "5"}, {PC_ACH_W6_POLES, "6"},
              {PC_ACH_W7_POLES, "7"}, {PC_ACH_W8_POLES, "8"}},
            {"Drapeaux du monde {n}", "Atteins le sommet de tous les mâts du monde {n} en une seule session."},
            {"Fahnen in Welt {n}", "Erreiche in einer Sitzung die Spitze jeder Fahnenstange in Welt {n}."},
            {"Bandiere del mondo {n}", "Raggiungi la cima di ogni asta del mondo {n} in una sola sessione."},
            {"Banderines del mundo {n}", "Alcanza lo alto de todos los mástiles del mundo {n} en una sola sesión."});
        add({{PC_ACH_ALL_EXITS, nullptr}},
            {"Tous les chemins", "Trouve toutes les sorties et utilise tous les canons."},
            {"Alle Wege offen", "Finde alle Ausgänge und benutze alle Kanonen."},
            {"Tutte le strade", "Trova tutte le uscite e usa tutti i cannoni."},
            {"Todos los caminos", "Encuentra todas las salidas y usa todos los cañones."});
        add({{PC_ACH_ALL_SPENT, nullptr}},
            {"Jusqu'à la dernière", "Ramasse les 240 pièces étoile et dépense-les toutes."},
            {"Bis zur letzten Münze", "Sammle alle 240 Sternenmünzen und gib sie alle aus."},
            {"Fino all'ultima", "Raccogli tutte le 240 monete Stella e spendile tutte."},
            {"Hasta la última", "Consigue las 240 monedas estrella y gástalas todas."});
        add({{PC_ACH_RED_HOUSE, nullptr}},
            {"Maison rouge", "Termine un niveau avec 11, 22 ou 33 au compteur pour faire apparaître une maison de Toad rouge."},
            {"Rotes Haus", "Beende einen Level mit 11, 22 oder 33 auf der Uhr, damit ein rotes Toad-Haus erscheint."},
            {"Casa rossa", "Termina un livello con 11, 22 o 33 sul timer per far apparire una casa di Toad rossa."},
            {"Casa roja", "Termina un nivel con 11, 22 o 33 en el contador para que aparezca una casa de Toad roja."});
        add({{PC_ACH_GUESS, nullptr}},
            {"Je l'avais dit !", "Dans une maison rouge, appuie avant de frapper le bloc et obtiens l'objet choisi. L pour le champignon, R pour la fleur de feu, bas pour la carapace bleue, haut pour le mini champignon."},
            {"Wie vorhergesagt", "Drücke im roten Haus vor dem Blocktreffer die passende Taste und erhalte das Item. L für Pilz, R für Feuerblume, unten für blauen Panzer, oben für Mini-Pilz."},
            {"L'avevo detto!", "Nella casa rossa premi il pulsante prima di colpire il blocco e ottieni l'oggetto scelto. L per il fungo, R per il fiore di fuoco, giù per il guscio blu, su per il minifungo."},
            {"¡Lo sabía!", "En una casa roja, pulsa antes de golpear el bloque y consigue el objeto elegido. L para el champiñón, R para la flor de fuego, abajo para el caparazón azul y arriba para el minichampiñón."});
        add({{PC_ACH_GREEN_HOUSE, nullptr}},
            {"Maison verte", "Termine un niveau avec 44, 55 ou 66 au compteur pour faire apparaître une maison de Toad verte."},
            {"Grünes Haus", "Beende einen Level mit 44, 55 oder 66 auf der Uhr, damit ein grünes Toad-Haus erscheint."},
            {"Casa verde", "Termina un livello con 44, 55 o 66 sul timer per far apparire una casa di Toad verde."},
            {"Casa verde", "Termina un nivel con 44, 55 o 66 en el contador para que aparezca una casa de Toad verde."});
        add({{PC_ACH_CARDS, nullptr}},
            {"Bowser en dernier", "Dans une maison verte, frappe tous les autres blocs avant de retourner la carte de Bowser."},
            {"Bowser zuletzt", "Triff im grünen Haus alle anderen Blöcke, bevor Bowsers Karte aufgedeckt wird."},
            {"Bowser per ultimo", "Nella casa verde colpisci tutti gli altri blocchi prima di scoprire la carta di Bowser."},
            {"Bowser para el final", "En una casa verde, golpea los demás bloques antes de destapar la carta de Bowser."});
        add({{PC_ACH_YELLOW_HOUSE, nullptr}},
            {"Maison orange", "Termine un niveau avec 77, 88 ou 99 au compteur pour faire apparaître une maison de Toad orange."},
            {"Oranges Haus", "Beende einen Level mit 77, 88 oder 99 auf der Uhr, damit ein oranges Toad-Haus erscheint."},
            {"Casa arancione", "Termina un livello con 77, 88 o 99 sul timer per far apparire una casa di Toad arancione."},
            {"Casa naranja", "Termina un nivel con 77, 88 o 99 en el contador para que aparezca una casa de Toad naranja."});
        add({{PC_ACH_MEGA_METER, nullptr}},
            {"Tout démolir", "Remplis la jauge de destruction avec Méga Mario."},
            {"Alles platt", "Fülle als Mega-Mario die Zerstörungsanzeige ganz."},
            {"Distruzione totale", "Riempi la barra della distruzione con Mega Mario."},
            {"Arrasa con todo", "Llena el medidor de destrucción con Mega Mario."});
        add({{PC_ACH_LUIGI, nullptr}},
            {"L'autre frère", "Termine un niveau avec Luigi."},
            {"Der andere Bruder", "Schließe einen Level mit Luigi ab."},
            {"L'altro fratello", "Completa un livello con Luigi."},
            {"El otro hermano", "Completa un nivel con Luigi."});
        add({{PC_ACH_CHALLENGE, nullptr}},
            {"Sans retour", "Termine un niveau en mode Défi secret."},
            {"Kein Zurück", "Beende einen Level im geheimen Herausforderungsmodus."},
            {"Senza ritorno", "Completa un livello nella modalità sfida segreta."},
            {"Sin vuelta atrás", "Completa un nivel en el modo desafío secreto."});
        add({{PC_ACH_POLE_BROKEN, nullptr}},
            {"Ça tombe !", "Termine un niveau en renversant le mât avec Méga Mario."},
            {"Baum fällt!", "Beende einen Level, indem du als Mega-Mario die Fahnenstange umwirfst."},
            {"Cade l'asta!", "Termina un livello abbattendo l'asta con Mega Mario."},
            {"¡Abajo el mástil!", "Termina un nivel derribando el mástil con Mega Mario."});
        add({{PC_ACH_STAR_FINISH, nullptr}},
            {"Arrivée étoilée", "Termine un niveau sous l'effet d'une étoile d'invincibilité."},
            {"Glänzendes Ziel", "Erreiche das Ziel, solange dich ein Stern unverwundbar macht."},
            {"Arrivo stellare", "Termina un livello mentre la stella ti rende invincibile."},
            {"Final estelar", "Acaba un nivel mientras sigas bajo el efecto de una estrella."});
        add({{PC_ACH_COIN_BLOCK, nullptr}},
            {"Coups rapides", "Frappe un bloc à pièces jusqu'à en faire sortir un champignon."},
            {"Schnelle Treffer", "Triff einen Münzblock so oft, dass ein Pilz erscheint."},
            {"Colpi rapidi", "Colpisci un blocco di monete finché non esce un fungo."},
            {"Golpes rápidos", "Golpea un bloque de monedas hasta que salga un champiñón."});
        add({{PC_ACH_RED_COINS, nullptr}},
            {"Huit en rouge", "Obtiens la récompense des huit pièces rouges."},
            {"Acht in Rot", "Hol dir die Belohnung für alle acht roten Münzen."},
            {"Otto in rosso", "Ottieni il premio per le otto monete rosse."},
            {"Ocho de color rojo", "Consigue la recompensa de las ocho monedas rojas."});
        add({{PC_ACH_BOWSER_FIRE, nullptr}},
            {"Bowser et les boules de feu", "Bats Bowser à coups de boules de feu."},
            {"Feuer gegen Bowser", "Besiege Bowser mit Feuerbällen."},
            {"Fuoco contro Bowser", "Sconfiggi Bowser con le palle di fuoco."},
            {"Fuego contra Bowser", "Derrota a Bowser con bolas de fuego."});
        add({{PC_ACH_BOWSER_SHELL, nullptr}},
            {"Bowser et la carapace bleue", "Bats Bowser avec la carapace bleue."},
            {"Panzer gegen Bowser", "Besiege Bowser mit dem blauen Panzer."},
            {"Il guscio blu contro Bowser", "Sconfiggi Bowser con il guscio blu."},
            {"Caparazón azul contra Bowser", "Derrota a Bowser con el caparazón azul."});
        add({{PC_ACH_BOWSER_MEGA, nullptr}},
            {"Méga Mario contre Bowser", "Bats Bowser avec Méga Mario."},
            {"Mega-Mario gegen Bowser", "Besiege Bowser als Mega-Mario."},
            {"Mega Mario contro Bowser", "Sconfiggi Bowser con Mega Mario."},
            {"Mega Mario contra Bowser", "Derrota a Bowser con Mega Mario."});
        add({{PC_ACH_MINI_BOWSER, "1"}, {PC_ACH_MINI_MUMMIPOKEY, "2"}, {PC_ACH_MINI_CHEEPSKIPPER, "3"},
              {PC_ACH_MINI_MEGA_GOOMBA, "4"}, {PC_ACH_MINI_PETEY, "5"}, {PC_ACH_MINI_MONTY_TANK, "6"},
              {PC_ACH_MINI_LAKITHUNDER, "7"}},
            {"Mini Mario contre le boss du monde {n}", "Bats le boss du monde {n} avec Mini Mario."},
            {"Mini-Mario gegen den Boss in Welt {n}", "Besiege den Boss in Welt {n} als Mini-Mario."},
            {"Mini Mario contro il boss del mondo {n}", "Sconfiggi il boss del mondo {n} con Mini Mario."},
            {"Mini Mario contra el jefe del mundo {n}", "Derrota al jefe del mundo {n} con Mini Mario."});
        add({{PC_ACH_MINI_FINAL, nullptr}},
            {"Mini Mario contre père et fils", "Bats Bowser Jr. et Bowser géant avec Mini Mario."},
            {"Mini-Mario gegen Vater und Sohn", "Besiege Bowser Jr. und den riesigen Bowser als Mini-Mario."},
            {"Mini Mario contro padre e figlio", "Sconfiggi Bowser Jr. e Bowser gigante con Mini Mario."},
            {"Mini Mario contra padre e hijo", "Derrota a Bowsy y a Bowser gigante con Mini Mario."});
        add({{PC_ACH_SECRET_2_1, "2-1"}, {PC_ACH_SECRET_3_A, "3-A"}, {PC_ACH_SECRET_4_4, "4-4"},
              {PC_ACH_SECRET_5_3, "5-3"}, {PC_ACH_SECRET_6_1, "6-1"}, {PC_ACH_SECRET_8_2, "8-2"}},
            {"Salle secrète du niveau {n}", "Trouve la salle secrète du niveau {n}."},
            {"Geheimraum in {n}", "Finde den geheimen Raum in {n}."},
            {"Stanza segreta del livello {n}", "Trova la stanza segreta nel livello {n}."},
            {"Sala secreta del nivel {n}", "Encuentra la sala secreta del nivel {n}."});
        add({{PC_ACH_BEACH, nullptr}},
            {"Détour par la plage", "Au niveau 3-A, fais un détour par la petite plage et ramasse des pièces."},
            {"Abstecher zum Strand", "Besuche den kleinen Strand in 3-A und sammle dort Münzen."},
            {"Una gita in spiaggia", "Visita la spiaggetta di 3-A e raccogli delle monete."},
            {"Un día de playa", "Visita la pequeña playa de 3-A y recoge monedas allí."});
        add({{PC_ACH_CEILING, nullptr}},
            {"Sur le toit", "Passe au-dessus du plafond du niveau 5-2 et ramasse les pièces."},
            {"Auf dem Dach", "Gelange in 5-2 über die Decke und sammle dort die Münzen."},
            {"Sul tetto", "Supera il soffitto nel livello 5-2 e raccogli le monete."},
            {"En el tejado", "Sube por encima del techo de 5-2 y recoge las monedas."});
        add({{PC_ACH_SQUEEZE, nullptr}},
            {"Attention à la tête", "Dans le château du monde 1, passe sous le plafond mobile en un seul aller-retour."},
            {"Kopf einziehen", "Passiere die bewegliche Decke in der Burg von Welt 1, während sie einmal sinkt und steigt."},
            {"Occhio alla testa", "Nel castello del mondo 1, supera il soffitto mobile in una sola discesa e risalita."},
            {"Cuidado con la cabeza", "En el castillo del mundo 1, supera el techo móvil en una sola bajada y subida."});
        add({{PC_ACH_SHELL_COINS, nullptr}},
            {"Longue glissade", "Ramasse 50 pièces au niveau 2-1 en une seule glissade en carapace."},
            {"Lange Rutschpartie", "Sammle in 2-1 bei einer einzigen Panzerrutschpartie 50 Münzen."},
            {"Una lunga scivolata", "Raccogli 50 monete in 2-1 in una sola scivolata nel guscio."},
            {"Un largo deslizamiento", "Recoge 50 monedas en 2-1 deslizándote una sola vez con el caparazón."});
        add({{PC_ACH_DRY_FEET, nullptr}},
            {"Les pieds au sec", "Parcours tout le niveau 3-C avec Mini Mario sans toucher l'eau ni prendre de pièce."},
            {"Trockene Füße", "Schaffe 3-C von Anfang an als Mini-Mario, ohne das Wasser zu berühren oder Münzen zu sammeln."},
            {"Piedi asciutti", "Completa tutto il livello 3-C con Mini Mario senza toccare l'acqua né raccogliere monete."},
            {"Pies secos", "Completa todo el nivel 3-C con Mini Mario sin tocar el agua ni recoger monedas."});
        add({{PC_ACH_OFF_THE_GRASS, nullptr}},
            {"Pelouse interdite", "Depuis le début du niveau 4-A, atterris sur le tuyau vert final sans toucher l'herbe après ton premier saut."},
            {"Rasen betreten verboten", "Starte in 4-A und lande auf der grünen Röhre am Ende, ohne nach dem ersten Sprung Gras zu berühren."},
            {"Vietato calpestare l'erba", "Dall'inizio di 4-A atterra sul tubo verde finale senza toccare l'erba dopo il primo salto."},
            {"Prohibido pisar el césped", "Desde el inicio de 4-A, aterriza en la tubería verde final sin tocar la hierba tras el primer salto."});
        add({{PC_ACH_TOWER_COINS, nullptr}},
            {"Trésor de la tour", "Ramasse 85 pièces dans la tour du monde 5."},
            {"Turmschatz", "Sammle im Turm von Welt 5 85 Münzen."},
            {"Tesoro nella torre", "Raccogli 85 monete nella torre del mondo 5."},
            {"Tesoro en la torre", "Recoge 85 monedas en la torre del mundo 5."});
        add({{PC_ACH_SKY_COINS, nullptr}},
            {"Musique céleste", "Ramasse 60 pièces dans la zone secrète du ciel au niveau 6-2."},
            {"Himmelsmusik", "Sammle in 6-2 im geheimen Himmelsbereich 60 Münzen."},
            {"Musica nel cielo", "Raccogli 60 monete nella zona segreta in cielo di 6-2."},
            {"Música celestial", "Recoge 60 monedas en la zona secreta del cielo de 6-2."});
        add({{PC_ACH_BACK_ROOM, nullptr}},
            {"Terre ferme", "Depuis l'entrée du château du monde 6, rejoins la salle du fond sans monter sur une plateforme mobile ni devenir Mini Mario."},
            {"Fester Boden", "Erreiche vom Eingang der Burg in Welt 6 den hinteren Raum, ohne bewegliche Plattformen zu betreten oder Mini-Mario zu sein."},
            {"Terraferma", "Dall'ingresso del castello del mondo 6 raggiungi la stanza sul retro senza salire sulle piattaforme mobili né usare Mini Mario."},
            {"Tierra firme", "Desde la entrada del castillo del mundo 6, llega a la sala del fondo sin pisar plataformas móviles ni ser Mini Mario."});
        add({{PC_ACH_WIGGLER_COINS, nullptr}},
            {"Wiggler Express", "Ramasse 400 pièces sur le dos du Wiggler géant au niveau 7-3."},
            {"Wiggler-Express", "Sammle in 7-3 auf dem Rücken des riesigen Wigglers 400 Münzen."},
            {"Wiggler Express", "Raccogli 400 monete sul dorso del Torcibruco gigante in 7-3."},
            {"Floruga exprés", "Recoge 400 monedas a lomos de la Floruga gigante en 7-3."});
        add({{PC_ACH_MONEYBAG, nullptr}},
            {"Argent bien gagné", "Bats un sac de pièces et obtiens une vie supplémentaire."},
            {"Hart verdient", "Besiege einen Geldsack und erhalte dafür ein Extraleben."},
            {"Soldi ben guadagnati", "Sconfiggi un sacco di monete e ottieni una vita extra."},
            {"Dinero bien ganado", "Derrota a una bolsa de monedas y consigue una vida extra."});
        add({{PC_ACH_SLALOM_GOAL, nullptr}},
            {"Slalom boule de neige", "Franchis la ligne d'arrivée du slalom."},
            {"Schneeballslalom", "Erreiche das Ziel beim Schneeballslalom."},
            {"Slalom sulla neve", "Raggiungi il traguardo nello slalom con la palla di neve."},
            {"Eslalon en la nieve", "Llega a la meta en el eslalon con la bola de nieve."});
        add({{PC_ACH_SLALOM_ROW, nullptr}},
            {"Trois slaloms de suite", "Franchis trois fois de suite la ligne d'arrivée du slalom boule de neige."},
            {"Drei Slalomläufe in Folge", "Erreiche beim Schneeballslalom dreimal hintereinander das Ziel."},
            {"Tre slalom di fila", "Taglia il traguardo dello slalom sulla neve tre volte di fila."},
            {"Tres eslálones seguidos", "Llega a la meta tres veces seguidas en el eslalon con la bola de nieve."});
        add({{PC_ACH_LAKITU_11, "11"}, {PC_ACH_LAKITU_22, "22"}},
            {"Les {n} lancers de Lakitu", "Envoie {n} œufs de Hériss dans les tuyaux avec Lakitu."},
            {"Lakitus {n} Würfe", "Wirf mit Lakitu {n} Stachi-Eier in die Röhren."},
            {"I {n} lanci di Lakitu", "Lancia {n} uova di Koopistrice nei tubi con Lakitu."},
            {"Los {n} lanzamientos de Lakitu", "Lanza {n} huevos de Pinchón a las tuberías con Lakitu."});
        add({{PC_ACH_BALLOON_GOAL, nullptr}},
            {"Course en ballon", "Rejoins le dirigeable dans la course en ballon."},
            {"Ballonrennen", "Erreiche beim Ballonrennen das Luftschiff."},
            {"Gara in mongolfiera", "Raggiungi la nave volante nella gara in mongolfiera."},
            {"Carrera de globos", "Alcanza la aeronave en la carrera de globos."});
        add({{PC_ACH_WANTED_30, nullptr}},
            {"Avis de recherche", "Termine le niveau 30 de l'avis de recherche."},
            {"Gesucht!", "Schließe bei der Fahndung Level 30 ab."},
            {"Ricercato!", "Supera il livello 30 nella caccia al ricercato."},
            {"¡Se busca!", "Supera el nivel 30 en la búsqueda del fugitivo."});
        add({{PC_ACH_WANTED_TIME, nullptr}},
            {"Recherche express", "Atteins 50 secondes au compteur dans l'avis de recherche."},
            {"Schnelle Fahndung", "Bringe die Uhr bei der Fahndung auf 50 Sekunden."},
            {"Ricerca lampo", "Porta il tempo a 50 secondi nella caccia al ricercato."},
            {"Búsqueda relámpago", "Consigue 50 segundos en el contador durante la búsqueda del fugitivo."});
        add({{PC_ACH_WIGGLER_20, nullptr}},
            {"Le bon Wiggler", "Termine le niveau 20 du jeu des Wiggler."},
            {"Der richtige Wiggler", "Schließe im Wiggler-Suchspiel Level 20 ab."},
            {"Il Torcibruco giusto", "Supera il livello 20 nel gioco dei Torcibruchi."},
            {"La Floruga correcta", "Supera el nivel 20 del juego de las Florugas."});
        add({{PC_ACH_WIGGLER_TIME, nullptr}},
            {"Wiggler chrono", "Atteins 50 secondes au compteur dans le jeu des Wiggler."},
            {"Wiggler auf Zeit", "Bringe die Uhr im Wiggler-Suchspiel auf 50 Sekunden."},
            {"Torcibruco a tempo", "Porta il tempo a 50 secondi nel gioco dei Torcibruchi."},
            {"Florugas contrarreloj", "Consigue 50 segundos en el contador del juego de las Florugas."});
        add({{PC_ACH_BOO_5, "5"}, {PC_ACH_BOO_11, "11"}},
            {"Les Boos cachés ({n})", "Termine le niveau {n} du cache-cache avec les Boos."},
            {"Versteckte Buu Huus ({n})", "Schließe beim Versteckspiel mit den Buu Huus Level {n} ab."},
            {"Boo nascosti ({n})", "Supera il livello {n} a nascondino con i Boo."},
            {"Boos escondidos ({n})", "Supera el nivel {n} del escondite con los Boos."});
        add({{PC_ACH_PANEL_11, "11"}, {PC_ACH_PANEL_22, "22"}},
            {"Puzzle ({n})", "Termine le niveau {n} du puzzle à panneaux."},
            {"Bilderrätsel ({n})", "Schließe beim Bilderrätsel Level {n} ab."},
            {"Rompicapo ({n})", "Supera il livello {n} del rompicapo a pannelli."},
            {"Puzle ({n})", "Supera el nivel {n} del puzle de paneles."});
        add({{PC_ACH_COINCENTRATION_22, "22"}, {PC_ACH_COINCENTRATION_33, "33"}},
            {"{n} pièces cachées", "Retrouve {n} pièces dans le jeu des pièces cachées."},
            {"{n} versteckte Münzen", "Finde {n} Münzen beim Münzsuchspiel."},
            {"{n} monete nascoste", "Trova {n} monete nel gioco delle monete nascoste."},
            {"{n} monedas ocultas", "Encuentra {n} monedas en el juego de las monedas ocultas."});
        add({{PC_ACH_MEMORY_55, nullptr}},
            {"Mémoire en or", "Possède 55 pièces dans le jeu de mémoire."},
            {"Goldenes Gedächtnis", "Besitze 55 Münzen beim Gedächtnisspiel."},
            {"Memoria d'oro", "Possiedi 55 monete nel gioco di memoria."},
            {"Memoria de oro", "Acumula 55 monedas en el juego de memoria."});
        add({{PC_ACH_MEMORY_15, nullptr}},
            {"Une mémoire sans faille", "Termine le niveau 15 du jeu de mémoire."},
            {"Gutes Gedächtnis", "Schließe beim Gedächtnisspiel Level 15 ab."},
            {"Memoria infallibile", "Supera il livello 15 del gioco di memoria."},
            {"Memoria infalible", "Supera el nivel 15 del juego de memoria."});
        add({{PC_ACH_POKER_44, "44"}, {PC_ACH_POKER_444, "444"}},
            {"Poker à {n} pièces", "Possède {n} pièces au poker illustré."},
            {"{n} Münzen beim Poker", "Besitze {n} Münzen beim Bilderpoker."},
            {"Poker da {n} monete", "Possiedi {n} monete al poker con le figure."},
            {"Póquer de {n} monedas", "Acumula {n} monedas en el póquer de dibujos."});
        add({{PC_ACH_PAIR_ROW, nullptr}},
            {"Trois tables de suite", "Vide la table trois fois de suite dans le jeu des paires."},
            {"Dreimal abgeräumt", "Räume beim Paarspiel dreimal in Folge den Tisch ab."},
            {"Tre tavoli di fila", "Libera il tavolo tre volte di fila nel gioco delle coppie."},
            {"Tres mesas seguidas", "Despeja la mesa tres veces seguidas en el juego de parejas."});
        add({{PC_ACH_PAIR_99, nullptr}},
            {"Des paires en or", "Possède 99 pièces dans le jeu des paires."},
            {"Goldene Paare", "Besitze 99 Münzen beim Paarspiel."},
            {"Coppie d'oro", "Possiedi 99 monete nel gioco delle coppie."},
            {"Parejas de oro", "Acumula 99 monedas en el juego de parejas."});
        add({{PC_ACH_DANGER_1111, "1111"}, {PC_ACH_DANGER_4444, "4444"}},
            {"Danger, Bob-omb ! ({n})", "Marque {n} points dans « Danger, Bob-omb ! »."},
            {"Vorsicht, Bob-omb! ({n})", "Erziele {n} Punkte bei «Vorsicht, Bob-omb!»."},
            {"Pericolo Bob-omba ({n})", "Totalizza {n} punti in «Pericolo Bob-omba»."},
            {"¡Peligro, Bob-omb! ({n})", "Consigue {n} puntos en «¡Peligro, Bob-omb!»."});
        add({{PC_ACH_MONTY_44, "44"}, {PC_ACH_MONTY_77, "77"}},
            {"Chasse aux taupes ({n})", "Marque {n} points dans « Chasse aux taupes »."},
            {"Maulwurfjagd ({n})", "Erziele {n} Punkte bei «Maulwurfjagd»."},
            {"Caccia alle talpe ({n})", "Totalizza {n} punti in «Caccia alle talpe»."},
            {"Caza de topos ({n})", "Consigue {n} puntos en «Caza de topos»."});
        add({{PC_ACH_SLIDES_10, "10"}, {PC_ACH_SLIDES_30, "30"}},
            {"Glissades de Mario ({n})", "Marque {n} points dans « Glissades de Mario »."},
            {"Marios Rutschen ({n})", "Erziele {n} Punkte bei «Marios Rutschen»."},
            {"Gli scivoli di Mario ({n})", "Totalizza {n} punti in «Gli scivoli di Mario»."},
            {"Toboganes de Mario ({n})", "Consigue {n} puntos en «Toboganes de Mario»."});
        add({{PC_ACH_SORT_40, "40"}, {PC_ACH_SORT_120, "120"}},
            {"Tri des Bob-ombs ({n})", "Marque {n} points dans « Tri des Bob-ombs »."},
            {"Bob-ombs sortieren ({n})", "Erziele {n} Punkte bei «Bob-ombs sortieren»."},
            {"Smista le Bob-ombe ({n})", "Totalizza {n} punti in «Smista le Bob-ombe»."},
            {"Clasifica los Bob-ombs ({n})", "Consigue {n} puntos en «Clasifica los Bob-ombs»."});
        add({{PC_ACH_BOUNCE_30, "30"}, {PC_ACH_BOUNCE_80, "80"}},
            {"Rebonds et cascades ({n})", "Marque {n} points dans « Rebonds et cascades »."},
            {"Hüpfen und Stampfen ({n})", "Erziele {n} Punkte bei «Hüpfen und Stampfen»."},
            {"Salti e rimbalzi ({n})", "Totalizza {n} punti in «Salti e rimbalzi»."},
            {"Saltos y rebotes ({n})", "Consigue {n} puntos en «Saltos y rebotes»."});
        add({{PC_ACH_SQUAD_20000, "20000"}, {PC_ACH_SQUAD_50000, "50000"}},
            {"Escadron Bob-omb ({n})", "Marque {n} points dans « Escadron Bob-omb »."},
            {"Bob-omb-Geschwader ({n})", "Erziele {n} Punkte bei «Bob-omb-Geschwader»."},
            {"Squadrone Bob-omba ({n})", "Totalizza {n} punti in «Squadrone Bob-omba»."},
            {"Escuadrón Bob-omb ({n})", "Consigue {n} puntos en «Escuadrón Bob-omb»."});
        add({{PC_ACH_TRAMPOLINE_10, "10"}, {PC_ACH_TRAMPOLINE_40, "40"}},
            {"Trampolines ({n})", "Marque {n} points dans « Trampolines »."},
            {"Trampolinspringen ({n})", "Erziele {n} Punkte bei «Trampolinspringen»."},
            {"Trampolini ({n})", "Totalizza {n} punti in «Trampolini»."},
            {"Trampolines ({n})", "Consigue {n} puntos en «Trampolines»."});
        add({{PC_ACH_MINI_DRY_BOWSER, nullptr}},
            {"Mini Mario contre Bowser Skelet", "Bats Bowser Skelet avec Mini Mario."},
            {"Mini-Mario gegen Knochen-Bowser", "Besiege Knochen-Bowser als Mini-Mario."},
            {"Mini Mario contro Skelobowser", "Sconfiggi Skelobowser con Mini Mario."},
            {"Mini Mario contra Bowsitos", "Derrota a Bowsitos con Mini Mario."});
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
    if (language > 0 && language < int(std::size(cartridge::kLanguages)))
    {
        const auto& entry = Catalog().at(id);
        const auto& copy = entry.text[language - 1];
        if (copy.title && copy.description)
            return {Format(copy.title, entry.number), Format(copy.description, entry.number)};
    }
    return {achievements::Title(id), achievements::Text(id)};
}
} // namespace ui
