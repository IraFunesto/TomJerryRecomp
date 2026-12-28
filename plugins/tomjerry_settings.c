/*
 * The launcher's settings inside the game's own menus.
 *
 * OPTIONS: PLAYERS, PICTURE AND SOUND and GAME stand in the list with the
 * game's lines, and open in the same frame; they are written by the menu's text
 * drawer and moved with its buttons. PLAYERS has the place of CENTER SCREEN: that
 * moved the picture for a television that cuts it, and past a point it shook
 * and could not be brought back (a position saved by it goes to the default).
 * The pause menu has the same pages behind one more line, SETTINGS, and before
 * it a line that chooses the music.
 *
 * What the rows are and do is the runtime's (psx_mod_settings_*). With other PCs
 * the menus run on all of them at once: there the lines of OPTIONS do nothing,
 * the music is changed for all, and the pause's SETTINGS open on the own PC
 * alone, drawn from outside the game (local_draw). The volumes, stereo and
 * vibration are each PC's own there (s_mine): the game has them full on every
 * PC and each turns its own sound down after it. Only who paused sees the
 * lines; the others see who it was.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "gpu_render.h"
#include "mod_plugins.h"
#include "tomjerry_state.h"

/* FRONTEND.OVL */
#define FN_TEXT      0x8004776Cu   /* (text, x, y, w; h, grey, shining, centred) */
#define FN_LIST      0x8004F2B4u   /* (selection, rows, first text, all) */
#define RA_LIST      0x8004DF3Cu   /* the options page's calls */
#define FN_ACTION    0x8004F820u   /* (edge, page) -> page */
#define RA_ACTION    0x8004DF84u
#define FN_MOVE      0x8004F408u   /* (edge, selection, first, last; ..) -> selection */
#define RA_MOVE      0x8004DFA8u
#define FN_SOUND     0x8001507Cu   /* (sound, volume) */
#define ITEM_TEXTS   0x8007C6C8u
#define T_LANGUAGE   11u           /* then AUDIO, CENTER SCREEN, CONTROLLER */
#define DEMO_IN      0x80052E48u
#define GLYPHS       0x80051CBCu   /* letters drawn this frame: the game stops at 300 */
/* GAME.OVL */
#define FN_P_BEGIN   0x800607DCu   /* (buffer): each picture of the pause */
#define RA_P_BEGIN   0x8005EE5Cu
#define FN_P_TEXT    0x80060814u   /* (text, x, y, w; h, colour, buffer, centred) */
#define RA_P_ROW     0x8005F138u   /* the lines: with the hidden menu, without */
#define RA_P_ROW2    0x8005F208u
#define RA_P_HEAD    0x8005EF7Cu   /* PAUSED BY, the first player and the second */
#define RA_P_HEAD2   0x8005EFF0u
#define RA_P_LAST    0x8005F570u
#define FN_P_SOUND   0x8003DE58u
#define FN_PANEL     0x800432A8u   /* the panel's five pieces are ready, */
#define RA_PANEL     0x80042F18u   /* on the stack, when it comes from here */
#define PANEL_PAGE   0x80050EB4u   /* the page they are for */
#define P_BUFFER     0x8006A520u
#define RA_P_STEREO  0x8005F330u   /* the values of the lines 1 to 4 */
#define RA_P_SFX     0x8005F384u
#define RA_P_MUSIC   0x8005F3D8u
#define RA_P_VIBRA   0x8005F460u
#define P_WORDS      0x8006F788u   /* -> texts: .., .., YES, NO */
#define RA_WINDOW0   0x80060238u   /* the dark window's middle, before its edges */
#define O_STEREO     0x8003264Eu   /* half: 0 yes */
#define O_SFX        0x80032630u   /* 0 to 9 */
#define O_MUSIC      0x80032624u
#define O_VIBRATION  0x80032650u   /* half: 1 yes */
#define FN_SFX_VOL   0x80015168u
#define FN_MUSIC_VOL 0x800151E4u
#define FN_TRACK_VOL 0x80017F3Cu   /* (0: the one that plays, volume) */
#define FN_STEREO    0x80018498u
#define FN_MONO      0x800184D8u
#define P_COLOUR     0x8006A510u   /* then the chosen line's */
#define P_GLYPHS     0x8006A6B4u
#define FN_P_READY   0x80060300u   /* waits for the screen, before the lines are drawn */
#define RA_P_READY   0x8005FE80u
#define FN_MOVE_IMAGE 0x80024958u /* ({x, y, w, h}, to x, to y) */
#define P_HIDDEN     0x80032618u   /* 1: the hidden menu, 8 lines */

#define MENU_CODE_AT 0x80041680u   /* FRONTEND.OVL is there */
#define MENU_CODE    0x0C012865u
#define OPTIONS_LINE 0x8003264Au
#define EDGES        0x8003272Cu   /* pad 1, pad 2 */
#define HELD         0x80032744u
#define STICK        0x800332B4u   /* pad 1: x, y */
#define PAD_TYPE     0x800327D1u
#define LANGUAGE     0x80032620u   /* EN FR DE ES IT NL DA */
#define SCREEN_X     0x8003265Cu
#define SCREEN_Y     0x8003265Eu
#define B_START      0x0008u
#define B_UP         0x0010u
#define B_RIGHT      0x0020u
#define B_DOWN       0x0040u
#define B_LEFT       0x0080u
#define B_TRIANGLE   0x1000u
#define B_CIRCLE     0x2000u
#define B_CROSS      0x4000u

int tj_online_playing(void);
void tj_rooms_choose(int fine);
int psx_modrb_resimulating(void);

/* the labels, in the game's languages after English */
static const char* const s_labels[][7] = {
    { "Settings", "Réglages", "Einstellungen", "Ajustes", "Impostazioni", "Instellingen", "Indstillinger" },
    { "Picture and sound", "Image et son", "Bild und Ton", "Imagen y sonido", "Immagine e suono", "Beeld en geluid", "Billede og lyd" },
    { "Game", "Jeu", "Spiel", "Juego", "Gioco", "Spel", "Spil" },
    { "Player", "Joueur", "Spieler", "Jugador", "Giocatore", "Speler", "Spiller" },
    { "Nobody", "Personne", "Niemand", "Nadie", "Nessuno", "Niemand", "Ingen" },
    { "Keyboard", "Clavier", "Tastatur", "Teclado", "Tastiera", "Toetsenbord", "Tastatur" },
    { "Not connected", "Non connectée", "Nicht verbunden", "No conectado", "Non collegato", "Niet verbonden", "Ikke tilsluttet" },
    { "Type", "Type", "Typ", "Tipo", "Tipo", "Type", "Type" },
    { "Analog", "Analogique", "Analog", "Analógico", "Analogico", "Analoog", "Analog" },
    { "Digital", "Numérique", "Digital", "Digital", "Digitale", "Digitaal", "Digital" },
    { "Screen", "Écran", "Anzeige", "Pantalla", "Schermo", "Scherm", "Skærm" },
    { "Window", "Fenêtre", "Fenster", "Ventana", "Finestra", "Venster", "Vindue" },
    { "Full screen", "Plein écran", "Vollbild", "Pantalla completa", "Schermo intero", "Volledig scherm", "Fuld skærm" },
    { "Exclusive full screen", "Plein écran exclusif", "Exklusives Vollbild", "Pantalla completa exclusiva", "Schermo intero esclusivo", "Exclusief volledig scherm", "Eksklusiv fuld skærm" },
    { "Volume", "Volume", "Lautstärke", "Volumen", "Volume", "Volume", "Lydstyrke" },
    { "Scanlines", "Lignes de balayage", "Scanlines", "Líneas de barrido", "Linee del televisore", "Scanlijnen", "Scanlinjer" },
    { "Renderer", "Moteur graphique", "Renderer", "Motor gráfico", "Motore grafico", "Renderer", "Renderer" },
    { "Resolution", "Résolution", "Auflösung", "Resolución", "Risoluzione", "Resolutie", "Opløsning" },
    { "Native", "D'origine", "Original", "Original", "Originale", "Origineel", "Original" },
    { "Match display", "Comme l'écran", "Wie der Bildschirm", "Como la pantalla", "Come lo schermo", "Zoals het scherm", "Som skærmen" },
    { "Texture filter", "Filtre des textures", "Texturfilter", "Filtro de texturas", "Filtro texture", "Textuurfilter", "Teksturfilter" },
    { "Smooth", "Doux", "Weich", "Suave", "Morbido", "Zacht", "Blød" },
    { "Sharp", "Net", "Scharf", "Nítido", "Nitido", "Scherp", "Skarp" },
    { "Antialiasing", "Anticrénelage", "Kantenglättung", "Antialiasing", "Antialiasing", "Antialiasing", "Kantudjævning" },
    { "On", "Oui", "Ein", "Sí", "Sì", "Aan", "Til" },
    { "Off", "Non", "Aus", "No", "No", "Uit", "Fra" },
    { "Restart the level", "Recommencer le niveau", "Level neu starten", "Reiniciar el nivel", "Riavvia il livello", "Level herstarten", "Genstart banen" },
    { "Restart the game now", "Redémarrer le jeu", "Spiel jetzt neu starten", "Reiniciar el juego", "Riavvia il gioco adesso", "Spel nu herstarten", "Genstart spillet nu" },
    { "from the next start", "au prochain démarrage", "ab dem nächsten Start", "desde el próximo inicio", "dal prossimo avvio", "vanaf de volgende start", "fra næste start" },
    { "Track", "Morceau", "Titel", "Tema", "Brano", "Nummer", "Nummer" },
    { "Players", "Joueurs", "Spieler", "Jugadores", "Giocatori", "Spelers", "Spillere" },
    { "Back", "Retour", "Zurueck", "Volver", "Indietro", "Terug", "Tilbage" },
    { "Mod levels", "Niveaux mod", "Mod-Level", "Niveles mod", "Livelli mod", "Mod-levels", "Mod-baner" },
    { "Original levels", "Niveaux du jeu", "Originale", "Niveles del juego", "Livelli originali", "Originele levels", "Originale baner" },
    { "Press X on a new pad", "X sur une autre manette", "X auf neuem Controller", "X en el mando nuevo", "Premi X sul nuovo joypad", "X op nieuwe controller", "X paa ny controller" },
};

/* the names of the game options (English in the launcher too), in Italian */
static const char* const s_italian[][2] = {
    { "Every player has a controller already", "Tutti i giocatori hanno già un controller" },
    { "Not possible with the other choices", "Non si può insieme alle altre scelte" },
    { "Widescreen", "Schermo largo" },
    { "Textures", "Texture" },
    { "Power-up message", "Scritta potenziamenti" },
    { "Health as a number", "Vita in percentuale" },
    { "Throwing", "Lancio oggetti" },
    { "Putting traps down", "Trappole a terra" },
    { "Take, then X", "Con X" },
    { "One button", "Subito" },
    { "Bar only", "Solo barra" },
    { "Button icons", "Icone dei tasti" },
    { "Automatic", "Automatiche" },
    { "Bar and percentage", "Barra e numero" },
    { "Demo in the main menu", "Demo nel menu" },
    { "Does not start", "Non parte" },
    { "After 30 seconds", "Dopo 30 secondi" },
    { "Crosses the screen", "Scorre" },
    { "Stands still", "Ferma" },
    { "High definition", "Alta definizione" },
    { "Original textures", "Originali" },
    { "House and objects", "Casa e oggetti" },
    { "New graphics", "Grafica nuova" },
    { "Original graphics", "Grafica originale" },
    { "60 fps", "60 fps" },
    { "Italian text fix", "Correzione testi italiani" },
    { "Instant loading", "Caricamenti istantanei" },
    { "Other characters", "Altri personaggi" },
    { "Levels from text files", "Livelli da file di testo" },
    { "ALLROOMS test level", "Livello di prova ALLROOMS" },
    { "Every door open", "Tutte le porte aperte" },
    { "Random weapons", "Armi a caso" },
    { "Native 3D renderer", "Renderer 3D nativo" },
    { "D-pad movement", "Movimento con la croce" },
    { "No PS1 memory limit", "Memoria oltre la PS1" },
    { "Online play", "Gioco online" },
    { "All levels open", "Tutti i livelli aperti" },
    { "No end credits", "Senza titoli di coda" },
    { "Hidden pause menu", "Menu di pausa nascosto" },
    { "Aspect ratio", "Formato dello schermo" },
    { "Fit to window", "Come la finestra" },
    { "HUD size", "Grandezza dell'HUD" },
    { "HUD place", "Posto dell'HUD" },
    { "Always in the picture", "Sempre nell'immagine" },
    { "In the black, if any", "Nel nero" },
    { "Frame rate", "Velocità" },
    { "VSync on high-refresh monitors", "VSync sui monitor veloci" },
    { "In Jerry's place", "Al posto di Jerry" },
    { "In Tom's place", "Al posto di Tom" },
    { "Quackers", "Quackers la paperella" },
    { "Spike", "Spike il cane" },
    { "Toodles", "Toodles la gatta" },
    { "Connection", "Connessione" },
    { "Delay", "Ritardo" },
    { "Opponent's view", "Visuale dell'avversario" },
    { "Hidden", "Nascosta" },
    { "Shown", "Visibile" },
    { "Player names", "Nomi dei giocatori" },
    { "If the games differ", "Se si separano" },
    { "Realign at once", "Riallinea subito" },
    { "Never in a match", "Mai in partita" },
    { "Over the head", "Sopra la testa" },
    { "By the health bar", "Accanto alla barra vita" },
};

static int language(void) {
    const uint32_t l = psx_mod_read_word(LANGUAGE);
    return l < 7u ? (int)l : 0;
}

static const char* translate(const char* text) {
    const int l = language();
    if (!l) return NULL;
    for (size_t i = 0; i < sizeof s_labels / sizeof *s_labels; ++i)
        if (!strcmp(text, s_labels[i][0])) return s_labels[i][l];
    if (l != 4) return NULL;
    for (size_t i = 0; i < sizeof s_italian / sizeof *s_italian; ++i)
        if (!strcmp(text, s_italian[i][0])) return s_italian[i][1];
    return NULL;
}
static const char* say(const char* text) { const char* t = translate(text); return t ? t : text; }

/* In the letters the menus have: capitals, digits, the hyphen and some accents
 * (anything else is no letter to the game's drawer, and can stop it). */
#define game_letters tj_game_letters
void tj_game_letters(char* out, size_t cap, const char* in) {
    static const uint8_t k_own[] = { 0xC1, 0xC4, 0xC5, 0xC6, 0xC8, 0xC9, 0xCD, 0xD1, 0xD3, 0xD6, 0xD8, 0xDA, 0xDC };
    static const char k_plain[] = "AAAAAAACEEEEIIIIDNOOOOO OUUUUY S";
    size_t n = 0;
    for (const uint8_t* s = (const uint8_t*)in; *s && n + 1 < cap; ++s) {
        uint32_t c = *s;
        if (c >= 0xC0u) {                          /* UTF-8 */
            const int more = c >= 0xF0u ? 3 : c >= 0xE0u ? 2 : 1;
            c = more == 1 ? (c & 31u) << 6 | (s[1] & 63u) : ' ';
            for (int i = 0; i < more && s[1]; ++i) ++s;
        }
        if ((c >= 'a' && c <= 'z') || (c >= 0xE0u && c <= 0xFEu)) c -= 32u;
        c = c == 0xC0u ? 0xC1u : c == 0xC8u ? 0xC9u : c;      /* (one accent a letter: the grave ones are not in the match's letters) */
        if (c >= 0xC0u && c < 0xE0u) { if (!memchr(k_own, (int)c, sizeof k_own)) c = (uint8_t)k_plain[c - 0xC0u]; }
        else if (c == ':') c = '-';
        else if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) c = ' ';
        if (c == ' ' && (!n || out[n - 1] == ' ')) continue;
        out[n++] = (char)c;
    }
    while (n && out[n - 1] == ' ') --n;
    out[n] = 0;
}

/* ---- the pages ------------------------------------------------------------- */
enum { CLOSED = -2, LIST = -1 };   /* else the runtime's tab; LIST: the three, in the pause */
static const char* const s_tab[3] = { "Players", "Picture and sound", "Game" };
static int s_page = CLOSED, s_sel, s_top, s_pause;
static int text_at(struct CPUState* cpu, uint32_t fn, const char* text, int x, int y, int w, int h, uint32_t a5, uint32_t a6, int centred);
/* the level book's line about its other levels: "L1 MOD LEVELS", as the button is called on this pad */
int tj_book_hint(struct CPUState* cpu, int own, int x, int y) {
    char words[64], t[80];
    game_letters(words, sizeof words, say(own ? "Original levels" : "Mod levels"));
    snprintf(t, sizeof t, "%s  %s", tj_shoulder_name(own), words);
    const int n = (int)strlen(t);
    const int w = n * 13 > 190 ? 190 / n : 13;
    return text_at(cpu, FN_TEXT, t, x - n * w / 2, y, w, 18, 0, 0, 0);     /* centred is always on the screen's middle */
}
/* With other PCs the page is this one's alone: the game must do the same on all
 * of them, so it stays in its pause, told of no button, while the page is
 * drawn over it from here, out of the game's memory (local_draw). */
static int s_local;
static uint32_t s_local_held, s_drawn;
static uint32_t s_now, s_seen, s_was, s_repeat, s_status_at;
static char s_status[96];

static void show_status(const char* text) {
    snprintf(s_status, sizeof s_status, "%s", text);
    s_status_at = s_now;
}
static void page_open(int page, int pause) {
    if (page >= 0 && !psx_mod_settings_open(page == 2 && s_local ? 3 : page)) return;   /* in a match with others, what is each one's own */
    s_page = page; s_pause = pause;
    s_sel = s_top = 0;
    s_was = ~0u;                                   /* what is held now does not count */
    s_status[0] = 0;
    s_seen = s_drawn = s_now;
}
static void page_close(void) {
    if (s_page != CLOSED) psx_mod_settings_close();
    s_page = CLOSED;
}
static int page_rows(void) {
    if (s_page == LIST) return 4;
    int n = psx_mod_settings_rows();
    PSXModSettingsRow r;
    if (s_local && n && psx_mod_settings_row(n - 1, &r) && r.kind == PSX_MOD_SETTINGS_ACTION) --n;   /* no restart in a match */
    return n + s_pause;
}
static void page_row(int i, char* label, char* value, size_t cap) {
    PSXModSettingsRow r;
    label[0] = value[0] = 0;
    if (s_page == LIST && i < page_rows() - 1) game_letters(label, cap, say(s_tab[i]));
    else if (s_page != LIST && i < page_rows() - s_pause && psx_mod_settings_row(i, &r)) {
        label[0] = label[1] = ' ';
        game_letters(label + (r.indent ? 2 : 0), cap - 2u, r.label);
        for (char* t; (t = strstr(r.value, " Wireless Controller")) != NULL;) memmove(t, t + 20, strlen(t + 20) + 1u);
        game_letters(value, cap, r.value);
    } else game_letters(label, cap, say("Back"));
}
static void page_title(char* out, size_t cap, int rows) {
    char t[96];
    if (s_status[0] && s_now - s_status_at < 200u) {
        game_letters(out, cap, s_status);
        return;
    }
    game_letters(t, sizeof t, say(s_page == LIST ? "Settings" : s_tab[s_page]));
    if (page_rows() > rows) snprintf(out, cap, "%s   %d-%d", t, s_sel + 1, page_rows());
    else snprintf(out, cap, "%s", t);
}
static void page_scroll(int rows) {
    const int n = page_rows();
    if (s_sel >= n) s_sel = n - 1;
    if (s_sel < s_top) s_top = s_sel;
    if (s_sel >= s_top + rows) s_top = s_sel - rows + 1;
    if (s_top > n - rows) s_top = n - rows;
    if (s_top < 0) s_top = 0;
}

/* every player's buttons that count now: pressed, or a direction held on */
static uint32_t buttons(void) {
    uint32_t held = psx_mod_read_word(HELD) | psx_mod_read_word(HELD + 4u);
    for (int i = 2; i < 4; ++i) held |= tj_four_buttons(i);
    if (s_local) held = s_local_held;
    else if (psx_mod_read_byte(PAD_TYPE) >> 4 == 7u) {
        const uint32_t x = psx_mod_read_byte(STICK), y = psx_mod_read_byte(STICK + 1u);
        held |= (x < 30u ? B_LEFT : x > 230u ? B_RIGHT : 0u) | (y < 30u ? B_UP : y > 230u ? B_DOWN : 0u);
    }
    held &= 0xFFFFu;
    uint32_t edge = held & ~s_was;
    const uint32_t dir = held & (B_UP | B_DOWN | B_LEFT | B_RIGHT);
    if (edge || !dir) s_repeat = s_now + 22u;
    else if ((int32_t)(s_now - s_repeat) >= 0) { edge = dir; s_repeat = s_now + 6u; }
    s_was = held;
    return edge;
}
/* -> the sound: 0 none, 2 a move, 4 back, 5 a choice */
static int page_input(void) {
    s_seen = s_now;
    if (s_page != LIST && psx_mod_settings_poll()) {
        s_was = ~0u;
        if (!psx_mod_settings_status()[0]) return 0;
        show_status(psx_mod_settings_status());
        return 5;
    }
    const uint32_t e = buttons();
    const int n = page_rows();
    if (e & (B_TRIANGLE | B_CIRCLE) || (e & B_CROSS && s_pause && s_sel == n - 1)) {
        const int tab = s_page;
        page_close();
        if (s_pause && tab != LIST) { page_open(LIST, 1); s_sel = tab; }
        return 4;
    }
    if (e & (B_UP | B_DOWN)) { s_sel = (s_sel + (e & B_UP ? n - 1 : 1)) % n; return 2; }
    if (s_page == LIST) {
        if (!(e & B_CROSS)) return 0;
        page_open(s_sel, 1);
        return 5;
    }
    PSXModSettingsRow r;
    if (e & (B_LEFT | B_RIGHT | B_CROSS) && psx_mod_settings_row(s_sel, &r)) {
        psx_mod_settings_change(s_sel, e & B_LEFT ? -1 : 1, (e & B_CROSS) != 0);
        if (!s_page) s_was = ~0u;                  /* another pad may be a player's now */
        if (psx_mod_settings_status()[0]) show_status(psx_mod_settings_status());
        else if (r.restart) show_status(say("from the next start"));
        return 2;
    }
    return 0;
}

static int s_calling;
/* a line written by the menu's own drawer (FN_TEXT, FN_P_TEXT) */
static int text_at(struct CPUState* cpu, uint32_t fn, const char* text, int x, int y, int w, int h, uint32_t a5, uint32_t a6, int centred) {
    const uint32_t n = (uint32_t)strlen(text), most = fn == FN_TEXT ? 285u : 240u;
    if (!n || n > 95u || psx_mod_read_word(fn == FN_TEXT ? GLYPHS : P_GLYPHS) + n > most) return 1;
    cpu->gpr[29] -= 128u;
    const uint32_t at = cpu->gpr[29] + 16u;
    for (uint32_t i = 0; i <= n; ++i) psx_mod_write_byte(at + i, (uint8_t)text[i]);
    const uint32_t a[8] = { at, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, a5, a6, (uint32_t)centred };
    tj_busy(&s_calling, 1, 0);
    const int ok = tj_call(cpu, fn, a, 8);
    s_calling = 0;
    if (ok) cpu->gpr[29] += 128u;
    return ok;
}
static int sound(struct CPUState* cpu, uint32_t fn, uint32_t id) {
    const uint32_t a[2] = { id, 15u };
    return !id || tj_call(cpu, fn, a, 2);
}
/* A line of the pause, drawn from here: the letters' pictures and colours are
 * those of the game's drawer (0x80060814). */
#define FN_P_NEXT    0x80060350u     /* after the lines are drawn */
#define RA_P_NEXT    0x8005FEC8u
#define P_LETTERS    0x8006A698u     /* a letter -> its picture, from 155 on */
#define P_ACCENTS    0x8003D228u     /* the code for the letters from 150 on */
#define P_SHADE      0x8006A93Cu     /* the colour at their foot */
#define PICTURES     0x8006B0F0u
void gpu_write_gp0(uint32_t val);
#define XY(x, y) ((uint32_t)(uint16_t)(int16_t)(y) << 16 | (uint16_t)(int16_t)(x))
uint32_t tj_letter_picture(int c) {
    c = c == 0xC0 ? 0xC1 : c == 0xC8 ? 0xC9 : c;
    if (c >= 150 && c < 253) {               /* ... each sets the picture's number */
        const uint32_t at = psx_mod_read_word(P_ACCENTS + 4u * (uint32_t)(c - 150));
        uint32_t op = psx_mod_read_word(at);
        if (op >> 26 == 2u) op = psx_mod_read_word(at + 4u);
        if (op >> 16 == 0x2412u) return op & 0xFFFFu;
    }
    if (c >= 'a' && c <= 'z') c -= 32;
    return psx_mod_read_byte(P_LETTERS + (uint32_t)(c & 255)) + 155u;
}
void tj_letters(const char* text, int x, int y, int w, int h, uint32_t top, uint32_t foot) {
    for (const uint8_t* t = (const uint8_t*)text; *t; ++t) {
        if (*t == ' ') { x += w; continue; }
        const uint32_t n = tj_letter_picture(*t);
        const uint32_t e = psx_mod_read_word(PICTURES) + 16u * n;
        const uint32_t px = psx_mod_read_half(e), py = psx_mod_read_half(e + 2u), bits = psx_mod_read_half(e + 12u);
        const uint32_t u0 = px << 2 & 255u, v0 = py & 255u, u1 = (u0 + (psx_mod_read_half(e + 8u) << (2u - (bits & 3u) & 3u)) - 1u) & 255u,
                       v1 = (v0 + psx_mod_read_half(e + 10u) - 1u) & 255u;
        const uint32_t clut = (uint32_t)psx_mod_read_half(e + 6u) << 6 | (psx_mod_read_half(e + 4u) >> 4 & 63u);
        const uint32_t page = (bits & 3u) << 7 | (py & 256u) >> 4 | (px & 1023u) >> 6;
        const uint32_t q[12] = { 0x3C000000u | top, XY(x, y), clut << 16 | v0 << 8 | u0, top, XY(x + w, y), page << 16 | v0 << 8 | u1,
                                 foot, XY(x, y + h), v1 << 8 | u0, foot, XY(x + w, y + h), v1 << 8 | u1 };
        for (int i = 0; i < 12; ++i) gpu_write_gp0(q[i]);
        x += w;
    }
}
static void local_text(const char* text, int x, int y, int w, int h, uint32_t colour) {
    tj_letters(text, x, y, w, h, psx_mod_read_word(colour) & 0xFFFFFFu, psx_mod_read_word(P_SHADE) & 0xFFFFFFu);
}
/* The pause's window is made for 4:3, x 50 to 470. On a wider picture a page of ours
 * has a wider one: so much more at each side. Only this PC's picture. */
static int s_shape;                              /* the margin when the pause began */
static int wider(void) {
    /* only Vulkan puts the wide sides back with the rest (pause_ready): else up to them */
    const int m = psx_mod_widescreen_own_x_margin() - 12, most = gr_backend() == GR_BACKEND_VULKAN ? 120 : 40;
    return m < 0 ? 0 : m > most ? most : m;
}
/* The window is ten rectangles one in the other, each a bit darker (0x80060238): their
 * parts that the wider one has more, so that it looks the same. */
static void wider_window(void) {
    const int e = wider(), hidden = psx_mod_read_word(P_HIDDEN) == 1u;
    if (!e) return;
    gpu_write_gp0(0xE1000040u);                    /* what is there less the colour */
    for (int k = 0; k < 10; ++k) {
        const int l = 50 + k, r = 470 - k, y0 = (hidden ? 20 : 35) + k, y1 = (hidden ? 230 : 207) - k;
        for (int side = 0; side < 2; ++side) {
            const int x0 = side ? r : l - e, x1 = side ? r + e : l;
            const uint32_t q[5] = { 0x2A0C0C0Cu, XY(x0, y0), XY(x1, y0), XY(x0, y1), XY(x1, y1) };
            for (int j = 0; j < 5; ++j) gpu_write_gp0(q[j]);
        }
    }
}
/* a page of the pause: every letter and space as wide, all lines the same if they
 * can (drawn from here: the game's drawer has a space of 16 whatever the letters) */
static void pause_page(int y, int rows) {
    const int x0 = 64 - wider(), x1 = 450 + wider(), most = x1 - x0;
    char label[96], value[96];
    int w = 14;
    page_scroll(rows);
    for (int i = 0; i < page_rows(); ++i) {
        page_row(i, label, value, sizeof label);
        const int n = (int)strlen(label) + (int)strlen(value) + (value[0] ? 2 : 0);
        if (n * w > most) w = most / n;
    }
    if (w < 10) w = 10;
    for (int i = s_top; i < page_rows() && i < s_top + rows; ++i, y += 15) {
        page_row(i, label, value, sizeof label);
        const int b = (int)strlen(value), n = (int)strlen(label) + b + (b ? 2 : 0), fit = n * w > most ? most / n : w;
        const uint32_t colour = P_COLOUR + (i == s_sel ? 4u : 0u);
        local_text(label, x0, y, fit, 15, colour);
        local_text(value, x1 - b * fit, y, fit, 15, colour);
    }
}
/* a page: rows lines from y on, step apart, between the columns x0 and x1 */
static int page_draw(struct CPUState* cpu, uint32_t fn, int x0, int x1, int y, int step, int rows, int w, int h) {
    const int menu = fn == FN_TEXT;
    const uint32_t buffer = menu ? 0u : psx_mod_read_word(P_BUFFER);
    page_scroll(rows);
    for (int i = s_top; i < page_rows() && i < s_top + rows; ++i, y += step) {
        char label[96], value[96];
        page_row(i, label, value, sizeof label);
        const int a = (int)strlen(label), b = (int)strlen(value), n = a + b + (b ? 2 : 0), fit = n * w > x1 - x0 ? (x1 - x0) / n : w;
        const uint32_t on = i == s_sel, a5 = menu ? 0u : P_COLOUR + 4u * on, a6 = menu ? on : buffer;
        if (!text_at(cpu, fn, label, x0, y, fit, h, a5, a6, 0)) return 0;
        if (!text_at(cpu, fn, value, x1 - b * fit, y, fit, h, a5, a6, 0)) return 0;
    }
    return 1;
}

/* ---- each PC's own sound and vibration, with other PCs ------------------------ */
enum { MY_STEREO, MY_SFX, MY_MUSIC, MY_VIBRATION, MINE };
static int s_mine[MINE] = { 1, 9, 9, 1 };
static int s_own_sound;            /* since the game went online, until its own values are back */
static int s_who;                  /* the pad that paused */
static char s_head[64];            /* PAUSED BY .. */
static void mine_read(void) {
    const uint32_t st = psx_mod_read_half(O_STEREO), sfx = psx_mod_read_word(O_SFX), mu = psx_mod_read_word(O_MUSIC), vi = psx_mod_read_half(O_VIBRATION);
    if (st > 1u || sfx > 9u || mu > 9u || vi > 1u) return;
    s_mine[MY_STEREO] = !st; s_mine[MY_SFX] = (int)sfx; s_mine[MY_MUSIC] = (int)mu; s_mine[MY_VIBRATION] = (int)vi;
}
/* the game's own values, as its menu sets them */
static int game_sound(struct CPUState* cpu, int stereo, int sfx, int music, int vibration) {
    if ((int)psx_mod_read_word(O_SFX) == sfx && (int)psx_mod_read_word(O_MUSIC) == music &&
        psx_mod_read_half(O_STEREO) == (uint32_t)!stereo && psx_mod_read_half(O_VIBRATION) == (uint32_t)vibration) return 1;
    psx_mod_write_half(O_STEREO, (uint16_t)!stereo);
    psx_mod_write_word(O_SFX, (uint32_t)sfx);
    psx_mod_write_word(O_MUSIC, (uint32_t)music);
    psx_mod_write_half(O_VIBRATION, (uint16_t)vibration);
    const uint32_t full = 127u, s = 819u * (uint32_t)sfx, m = 1638u * (uint32_t)music & 0xFFFEu, t[2] = { 0, m };
    return tj_call(cpu, stereo ? FN_STEREO : FN_MONO, &full, 1) && tj_call(cpu, FN_SFX_VOL, &s, 1) &&
           tj_call(cpu, FN_MUSIC_VOL, &m, 1) && tj_call(cpu, FN_TRACK_VOL, t, 2);
}
static void mine_apply(void) {
    /* While the PCs connect they go on unevenly, the slower ones waited for, and the music with
     * them: nothing is heard until the wait is over (its window is on the screen) */
    TjReady wait;
    static int silent;
    const int start = tj_start_shown(&wait);
    if (start != silent) { silent = start; printf("TOMJERRY SOUND: %s\n", start ? "off while the PCs connect" : "on again"); fflush(stdout); }
    if (start) { psx_mod_sound_mix(0, 0, 0); return; }
    if (tj_online_playing()) s_own_sound = 1;
    if (!s_own_sound) {
        /* not before the menu: the memory is empty and all would be 0 */
        if (!tj_online_session() && psx_mod_read_word(MENU_CODE_AT) == MENU_CODE) mine_read();
        psx_mod_sound_mix(256, 256, 0);
        psx_mod_rumble_off(0);
        return;
    }
    /* until the menu has set the game's to full: against what it has */
    const uint32_t sfx = psx_mod_read_word(O_SFX), mu = psx_mod_read_word(O_MUSIC);
    psx_mod_sound_mix(mu - 1u < 9u ? 256 * s_mine[MY_MUSIC] / (int)mu : 256, sfx - 1u < 9u ? 256 * s_mine[MY_SFX] / (int)sfx : 256, !s_mine[MY_STEREO]);
    psx_mod_rumble_off(!s_mine[MY_VIBRATION]);
}
static void mine_step(int line, int by) {
    if (line == 1 + MY_SFX || line == 1 + MY_MUSIC) s_mine[line - 1] = (s_mine[line - 1] + by + 10) % 10;
    else s_mine[line - 1] ^= 1;
}

/* ---- in OPTIONS --------------------------------------------------------------- */
/* the list: the game's lines, ours in the place of CENTER SCREEN and after */
static int list_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (s_calling || (cpu->gpr[31] | 0x80000000u) != RA_LIST) return 0;
    char t[96];
    if (tj_online_playing()) { if (!game_sound(cpu, 1, 9, 9, 1)) return 1; }
    else if (s_own_sound && !tj_online_session()) {
        if (!game_sound(cpu, s_mine[MY_STEREO], s_mine[MY_SFX], s_mine[MY_MUSIC], s_mine[MY_VIBRATION])) return 1;
        s_own_sound = 0;
    }
    cpu->gpr[2] = 0;
    if (s_page != CLOSED && !s_pause && !s_local) {
        const int rows = s_page ? 7 : 6;
        page_title(t, sizeof t, rows);
        int w = (int)strlen(t) * 18 > 430 ? 430 / (int)strlen(t) : 18;
        if (!text_at(cpu, FN_TEXT, t, 320, 52, w, 22, 0, 0, 1)) return 1;
        if (!page_draw(cpu, FN_TEXT, 118, 524, 88, 24, rows, 16, 18)) return 1;
        if (!s_page) {
            game_letters(t, sizeof t, say("Press X on a new pad"));
            for (char* x = t; tj_button_letter(0) && (x = strchr(x, 'X')) != NULL; ++x)      /* as that button is called on this pad */
                if ((x == t || x[-1] == ' ') && x[1] == ' ') { *x = tj_button_letter(0); break; }
            (void)text_at(cpu, FN_TEXT, t, 320, 238, 12, 16, 0, 0, 1);
        }
        return 1;
    }
    const uint32_t texts = psx_mod_read_word(ITEM_TEXTS);
    const int sel = (int16_t)psx_mod_read_half(OPTIONS_LINE);
    for (int i = 0; i < 6; ++i) {
        const int own = i == 2 || i > 3;
        if (own) game_letters(t, sizeof t, say(s_tab[i > 3 ? i - 3 : 0]));
        else {
            const uint32_t at = psx_mod_read_word(texts + 4u * (T_LANGUAGE + (uint32_t)i));
            for (uint32_t k = 0; k < sizeof t; ++k) if (!(t[k] = (char)psx_mod_read_byte(at + k))) break;
            t[sizeof t - 1] = 0;
        }
        const int n = (int)strlen(t), w = n * 26 > 430 ? 430 / n : 26;     /* no wider than what the menu repaints */
        if (!text_at(cpu, FN_TEXT, t, 320, 72 + 31 * i, w, 28, 0, i == sel, 1)) return 1;
    }
    return 1;
}
static int action_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_ACTION) return 0;
    if (s_page != CLOSED && !s_pause && !s_local) {
        if (!sound(cpu, FN_SOUND, (uint32_t)page_input())) return 1;
        psx_mod_write_word(DEMO_IN, 1800u);
        cpu->gpr[2] = cpu->gpr[5];                 /* the same page */
        return 1;
    }
    const int sel = (int16_t)psx_mod_read_half(OPTIONS_LINE);
    if ((sel != 2 && sel < 4) || (cpu->gpr[4] & 0xFFFFu) != B_CROSS) return 0;
    /* with other PCs it is of the one that pressed alone, as in the pause: the menu
     * goes on under it, the same on all, and the page is laid over the picture */
    if (!tj_online_playing()) { s_local = 0; page_open(sel == 2 ? 0 : sel - 3, 0); }
    else if (tj_online_own_pressed(B_CROSS)) { s_local = 1; page_open(sel == 2 ? 0 : sel - 3, 0); }
    if (!sound(cpu, FN_SOUND, 5u)) return 1;
    cpu->gpr[2] = cpu->gpr[5];
    return 1;
}
static int move_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_MOVE) return 0;
    if (s_page != CLOSED && !s_pause && !s_local) { cpu->gpr[2] = cpu->gpr[5]; return 1; }
    cpu->gpr[7] = 5u;
    return 0;
}

/* ---- in the pause --------------------------------------------------------------- */
/* The loop keeps its line in s5 (0 to the last, around); ours come after the
 * last. While one is chosen the game stays on VIBRATION and is told of no
 * button. With other PCs only who paused moves here, as in the game. */
#define FN_DRAW    0x800224F0u       /* (picture part): at once */
#define RA_WINDOW  0x800602B0u       /* the pause's dark window, ten rectangles */
#define FN_PAUSED 0x8005EB78u        /* (pad): the whole pause */
#define VIBRATION 4u
#define P_WHO     168u               /* in its frame */
enum { OWN_NONE, OWN_MUSIC, OWN_SETTINGS, OWN_RESTART };
/* what CONTINUE does when Tom has lost: the match ends, and the same level begins */
#define LOOP_END   0x800653B4u
#define PLAY_AGAIN 0x800653A4u
#define PAUSE_ON   0x8006A69Cu
#define FN_DISPLAY 0x80021EC0u       /* (0): nothing on the screen */
static struct { int32_t line; } s_own;   /* the chosen one of ours; the same on every PC */
static int paused_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    s_who = (int)(cpu->gpr[4] & 1u);
    s_shape = psx_mod_widescreen_own_x_margin();
    if (s_who && g_tj_pauser >= 2) s_who = g_tj_pauser;
    s_head[0] = 0;
    s_own.line = OWN_NONE;
    if (s_pause) page_close();
    return 0;
}
static void head_text(const char* t, int hidden) {
    const int n = (int)strlen(t), w = n * 15 > 380 ? 380 / n : 15;
    local_text(t, 260 - n * w / 2, hidden ? 35 : 50, w, 20, P_COLOUR);
}
static void page_head(int hidden, int rows) {
    char t[96];
    page_title(t, sizeof t, rows);
    head_text(t, hidden);
}
/* this PC's own page over the game's lines, once they are drawn */
static void local_lines(void) {
    const int hidden = psx_mod_read_word(P_HIDDEN) == 1u, rows = hidden ? 9 : 8;
    if (!tj_online_playing()) {
        if (s_page == CLOSED || !s_pause) return;
        wider_window();
        page_head(hidden, rows);
        pause_page(hidden ? 60 : 80, rows);
        return;
    }
    const int other = s_who != tj_online_slot();
    if (!other && (!s_local || s_page == CLOSED)) {  /* the lines are there: this PC's values */
        const int y0 = psx_mod_read_word(P_HIDDEN) == 1u ? 60 : 80;
        for (int i = 0; i < MINE; ++i) {
            char v[16] = "";
            if (i == MY_SFX || i == MY_MUSIC) snprintf(v, sizeof v, "%d", s_mine[i]);
            else {
                const uint32_t at = psx_mod_read_word(psx_mod_read_word(P_WORDS) + (s_mine[i] ? 8u : 12u));
                for (uint32_t k = 0; k + 1u < sizeof v; ++k) if (!(v[k] = (char)psx_mod_read_byte(at + k))) break;
            }
            local_text(v, 350, y0 + 15 * (i + 1), 15, 15, P_COLOUR);
        }
        return;
    }
    s_drawn = s_now;
    const uint32_t still[4] = { 0x80000000u, XY(0, 258), XY(0, 18), XY(512, 214) };
    for (int i = 0; i < 4; ++i) gpu_write_gp0(still[i]);
    if (!other) {
        wider_window();
        page_head(hidden, rows);
        pause_page(hidden ? 60 : 80, rows);
        return;
    }
    char t[96];
    /* the player's name in the character's place */
    snprintf(t, sizeof t, "%s", s_head);
    char* last = strrchr(t, ' ');
    if (last) tj_online_name(s_who, last + 1, 16u);
    head_text(t, hidden);
}
static void lines_done(void) { local_lines(); psx_mod_hold_picture(0); }
/* The graphics chip is still walking the lines when the game goes on. */
static int local_draw(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_P_NEXT) return 0;
    if (!psx_mod_after_list(lines_done)) lines_done();
    return 0;
}
int tj_local_page(TjLocalPage* o) {
    if (!s_local || s_page == CLOSED || s_pause) return 0;
    if (tj_match_loaded()) { page_close(); return 0; }
    s_drawn = s_now;
    memset(o, 0, sizeof *o);
    page_scroll(10);
    page_title(o->title, sizeof o->title, 10);
    for (int i = s_top; i < page_rows() && o->rows < 10; ++i, ++o->rows)
        page_row(i, o->label[o->rows], o->value[o->rows], sizeof o->label[0]);
    o->sel = s_sel - s_top;
    return 1;
}
/* the own pad's buttons, on their way to the others (tomjerry_online.c) */
void tj_settings_pad(PSXModPad* mine) {
    static int s_wait;                             /* until the last button is let go */
    if (s_local && s_page != CLOSED) {
        if (!tj_online_playing() || s_now - s_drawn > 20u) page_close();
        s_local_held = (uint16_t)~mine->buttons;
        if (mine->analog)
            s_local_held |= (mine->lx < 30 ? B_LEFT : mine->lx > 230 ? B_RIGHT : 0u) | (mine->ly < 30 ? B_UP : mine->ly > 230 ? B_DOWN : 0u);
        s_wait = 1;
        if (s_page != CLOSED && !(s_local_held & B_START)) (void)page_input();
        else page_close();
    } else if (!s_wait) return;
    if (s_page == CLOSED && mine->buttons == 0xFFFFu) s_wait = 0;
    mine->buttons = 0xFFFFu;
    mine->lx = mine->ly = mine->rx = mine->ry = 128;
}
static void no_edges(void) { psx_mod_write_word(EDGES, 0); psx_mod_write_word(EDGES + 4u, 0); }
/* The dark window, longer by our lines. */
static int window_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t ra = cpu->gpr[31] | 0x80000000u;
    if (tj_online_playing() && s_who != tj_online_slot() && (ra == RA_WINDOW || ra == RA_WINDOW0)) {
        /* another player's pause: as high as its one line (on the stack, which
         * the check of the two games leaves out) */
        const uint32_t a = cpu->gpr[4], from = psx_mod_read_word(P_HIDDEN) == 1u ? 20u : 35u;
        const uint32_t in = ra == RA_WINDOW ? psx_mod_read_half(a + 10u) - from : 0u, end = from + 50u - in;
        if (ra == RA_WINDOW0) { psx_mod_write_half(a + 10u, (uint16_t)from); psx_mod_write_half(a + 14u, (uint16_t)from); }
        psx_mod_write_half(a + 18u, (uint16_t)end);
        psx_mod_write_half(a + 22u, (uint16_t)end);
        return 0;
    }
    if (ra != RA_WINDOW) return 0;
    const uint32_t more = psx_mod_read_word(P_HIDDEN) == 1u ? 35u : 42u, a = cpu->gpr[4];
    psx_mod_write_half(a + 18u, (uint16_t)(psx_mod_read_half(a + 18u) + more));
    psx_mod_write_half(a + 22u, (uint16_t)(psx_mod_read_half(a + 22u) + more));
    return 0;
}
static int pause_begin(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_P_BEGIN) return 0;
    const uint32_t last = psx_mod_read_word(P_HIDDEN) == 1u ? 7u : 4u;
    const int who = (int)(psx_mod_read_word(cpu->gpr[29] + P_WHO) & 1u), own_last = OWN_RESTART;
    const uint32_t e = psx_mod_read_word(EDGES + 4u * (uint32_t)who) & 0xFFFFu;
    int id = 0, *line = &s_own.line;
    if ((psx_mod_read_word(EDGES) | psx_mod_read_word(EDGES + 4u)) & B_START) { if (s_pause) page_close(); return 0; }
    if (s_page != CLOSED && s_pause && !s_local) id = page_input();
    else if (*line && e & B_UP) { if (!--*line) cpu->gpr[21] = last; id = 2; }
    else if (*line && e & B_DOWN) { if (++*line > own_last) { *line = OWN_NONE; cpu->gpr[21] = 0; } id = 2; }
    else if (*line == OWN_SETTINGS && e & B_CROSS) {
        if (!tj_online_playing()) { s_local = 0; page_open(LIST, 1); }
        else if (s_who == tj_online_slot() && !psx_modrb_resimulating()) { s_local = 1; page_open(LIST, 1); }
        id = 5;
    }
    else if (*line == OWN_RESTART && e & B_CROSS) {
        static const uint32_t none[1] = {0};
        psx_mod_write_word(PAUSE_ON, 0u);
        psx_mod_write_word(LOOP_END, 1u);
        psx_mod_write_word(PLAY_AGAIN, 1u);
        if (!tj_call(cpu, FN_DISPLAY, none, 1)) return 1;
        id = 5;
    }
    else if (*line == OWN_MUSIC && e & (B_LEFT | B_RIGHT | B_CROSS)) {
        const int n = tj_music_count(), now = tj_music_now(cpu);
        tj_music_set(cpu, now < 0 ? 0 : (now + (e & B_LEFT ? n - 1 : 1)) % n);
        id = 2;
    }
    else if (!*line && tj_online_playing() && cpu->gpr[21] - 1u < MINE && e & (B_LEFT | B_RIGHT)) {
        if (s_who == tj_online_slot() && !psx_modrb_resimulating()) mine_step((int)cpu->gpr[21], e & B_LEFT ? -1 : 1);
        id = 2;
    }
    else if (!*line && e & B_DOWN && cpu->gpr[21] == last) { *line = OWN_MUSIC; id = 2; }
    else if (!*line && e & B_UP && !cpu->gpr[21]) { *line = own_last; id = 2; }
    if (*line) cpu->gpr[21] = VIBRATION;
    if (*line || id) no_edges();
    (void)sound(cpu, FN_P_SOUND, id ? 66u : 0u);
    return 0;
}
/* The game writes the lines over a still picture of the match and puts back
 * only the column of the values, from the copy of the picture it keeps under it
 * (240 lines lower): here all of it across, with the wide sides, for ours are wider. The page shown is
 * the one painted: until the lines are back (lines_done) the screen keeps the
 * last picture, or now and then one without them flashed by. */
static int pause_ready(struct CPUState* cpu, uint32_t address) {
    (void)address;
    static int s_in;
    if (s_in || (cpu->gpr[31] | 0x80000000u) != RA_P_READY) return 0;
    tj_busy(&s_in, 1, 0);
    const int ok = tj_call(cpu, FN_P_READY, NULL, 0);
    s_in = 0;
    if (!ok) return 1;
    psx_mod_hold_picture(1);
    /* with another shape of the window the picture kept has no sides any more: what was
     * written there would stay */
    const int m = psx_mod_widescreen_own_x_margin() + 2;
    for (int side = 0; m != s_shape + 2 && gr_backend() == GR_BACKEND_VULKAN && side < 2; ++side) {
        const int x0 = side ? 512 : -m, x1 = side ? 512 + m : 0;
        const uint32_t q[5] = { 0x28000000u, XY(x0, 18), XY(x1, 18), XY(x0, 232), XY(x1, 232) };
        for (int j = 0; j < 5; ++j) gpu_write_gp0(q[j]);
    }
    cpu->gpr[29] -= 16u;
    const uint32_t at = cpu->gpr[29] + 8u, a[3] = { at, 0u, 18u };
    psx_mod_write_word(at, (240u + 18u) << 16);
    psx_mod_write_word(at + 4u, 214u << 16 | 512u);
    if (!tj_call(cpu, FN_MOVE_IMAGE, a, 3)) return 1;
    cpu->gpr[29] += 16u;
    return 1;
}
static int pause_text(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const uint32_t ra = cpu->gpr[31] | 0x80000000u;
    if (s_calling || ra < RA_P_HEAD || ra > RA_P_LAST) return 0;
    const int row = ra == RA_P_ROW || ra == RA_P_ROW2, hidden = psx_mod_read_word(P_HIDDEN) == 1u, y = hidden ? 60 : 80;
    if (ra == RA_P_HEAD || ra == RA_P_HEAD2) {
        for (uint32_t k = 0; k < sizeof s_head; ++k) if (!(s_head[k] = (char)psx_mod_read_byte(cpu->gpr[4] + k))) break;
        s_head[sizeof s_head - 1] = 0;
        return s_page != CLOSED && s_pause && !s_local;      /* ours: local_lines */
    }
    if (ra < RA_P_ROW) return 0;
    if (s_page != CLOSED && s_pause && !s_local) return 1;
    if (tj_online_playing() && (ra == RA_P_STEREO || ra == RA_P_SFX || ra == RA_P_MUSIC || ra == RA_P_VIBRA)) return 1;   /* local_draw */
    if (row && !cpu->gpr[16]) {
        char t[96], v[96];
        const uint32_t buffer = psx_mod_read_word(P_BUFFER);
        const int at = y + (hidden ? 120 : 75), now = tj_music_now(cpu);
        uint32_t colour = P_COLOUR + (s_own.line == OWN_MUSIC ? 4u : 0u);
        game_letters(t, sizeof t, say("Track"));
        if (!text_at(cpu, FN_P_TEXT, t, 75, at, 12, 15, colour, buffer, 0)) return 1;
        if (now >= 0) tj_music_name(now, t, sizeof t); else snprintf(t, sizeof t, "-");
        game_letters(v, sizeof v, t);
        const int x = 430 - 12 * (int)strlen(v);
        if (!text_at(cpu, FN_P_TEXT, v, x < 350 ? x : 350, at, 12, 15, colour, buffer, 0)) return 1;
        colour = P_COLOUR + (s_own.line == OWN_SETTINGS ? 4u : 0u);
        game_letters(t, sizeof t, say("Settings"));
        if (!text_at(cpu, FN_P_TEXT, t, 75, at + 15, 12, 15, colour, buffer, 0)) return 1;
        colour = P_COLOUR + (s_own.line == OWN_RESTART ? 4u : 0u);
        game_letters(t, sizeof t, say("Restart the level"));
        if (!text_at(cpu, FN_P_TEXT, t, 75, at + 30, 12, 15, colour, buffer, 0)) return 1;
    }
    if (row && s_own.line) psx_mod_write_word(cpu->gpr[29] + 20u, P_COLOUR);
    return 0;
}

int tj_settings_page(void) { return s_page != CLOSED; }
/* The pad of whoever is hit shakes. The game keeps a strength for Jerry and one
 * for Tom (0x800327C0: 255 at a hit, 16 less a step) and gives them to pads 1 and
 * 2, whoever holds those. Here by the player: any character, any pad, any PC. */
static int s_shake[4], s_shaking;
int tj_shake_of(int player) { return player >= 0 && player < 4 ? s_shake[player] : 0; }
static int shake_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != 0x80044A38u) return 0;      /* where the game does it */
    const int i = tj_actor_slot(cpu->gpr[5]);
    if (i >= 0 && i < 4) s_shake[i] = 255;
    return 0;
}
static void shake_pads(void) {
    if (!tj_match_shown() || tj_match_paused()) {
        for (int i = 0; s_shaking && i < 4; ++i) { s_shake[i] = 0; psx_mod_rumble_player(i, -1, 0); }
        s_shaking = 0;
        return;
    }
    s_shaking = 1;
    const int n = tj_players(), on = tj_online_playing(), wanted = on || psx_mod_read_half(O_VIBRATION) == 1u;
    int pad[4] = {0, 0, 0, 0};
    for (int i = 0; i < n && i < 4; ++i) {
        const int own = on ? (i == tj_online_slot() ? 0 : -1) : i > 1 ? i : psx_mod_read_word(tj_actor(i) + 668u) == 0x800332B0u ? 0 : tj_two_players() ? 1 : -1;
        if (own >= 0 && wanted) pad[own] = s_shake[i];
    }
    static int log = -1;                      /* test (TJ_SHAKELOG=1): says which pads shake */
    if (log < 0) log = getenv("TJ_SHAKELOG") != NULL;
    for (int i = 0; i < 4; ++i) {
        if (log && pad[i] == 255) { printf("TJ SHAKE pad %d, step %u\n", i + 1, psx_mod_read_word(0x8006B104u)); fflush(stdout); }
        psx_mod_rumble_player(i, pad[i] > 0, pad[i]);
        s_shake[i] = s_shake[i] > 8 ? s_shake[i] - 8 : 0;
    }
}

/* The panel is painted again, in five flat pieces, to take the writing away; not
 * in the pages' own blue but in 16, 123, 165: a halo round Tom and Jerry and along
 * the frame. In the pages' colour (the main menu's is one step darker). */
static int panel_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if ((cpu->gpr[31] | 0x80000000u) != RA_PANEL) return 0;
    for (uint32_t at = cpu->gpr[29] + 16u, i = 0; i < 5u; ++i, at += 24u) {
        psx_mod_write_byte(at + 4u, 0u);
        psx_mod_write_byte(at + 5u, 123u);
        psx_mod_write_byte(at + 6u, psx_mod_read_word(PANEL_PAGE) ? 165u : 156u);
    }
    return 0;
}

/* The stars round the chosen line are drawn over the pages' picture, and only the five
 * pieces of the panel are painted again: a star on Tom's hand, or on the frame, stayed
 * there for good. Those that are not all on the pieces are not drawn. (The page's hints
 * are written just after the stars' packets are made, and before they are drawn.) */
#define PIECES     0x80050EB8u       /* 5 a page, four corners each: x, y in words */
#define STARS      0x800707D0u       /* 65 packets of 92 bytes, twice */
#define STAR_COUNT 65
#define DRAW_PAGE  0x80051514u
#define RA_HINT    0x8004978Cu       /* the first hint, on the pages with the panel */
static int on_pieces(const int32_t p[5][8], int x, int y) {
    for (int i = 0; i < 5; ++i) for (int t = 0; t < 2; ++t) {
        const int32_t *a = p[i] + 2 * t, *b = a + 2, *c = a + 4;
        const int32_t u = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]), v = (c[0] - b[0]) * (y - b[1]) - (c[1] - b[1]) * (x - b[0]),
                      w = (a[0] - c[0]) * (y - c[1]) - (a[1] - c[1]) * (x - c[0]);
        if ((u >= 0 && v >= 0 && w >= 0) || (u <= 0 && v <= 0 && w <= 0)) return 1;
    }
    return 0;
}
static int stars_filter(struct CPUState* cpu, uint32_t address) {
    (void)address;
    if (s_calling || (cpu->gpr[31] | 0x80000000u) != RA_HINT) return 0;
    const uint32_t page = psx_mod_read_word(PANEL_PAGE), from = STARS + 5980u * (psx_mod_read_word(DRAW_PAGE) & 1u);
    int32_t p[5][8];
    if (page > 7u) return 0;
    for (uint32_t i = 0; i < 40u; ++i) p[i / 8u][i % 8u] = (int32_t)psx_mod_read_word(PIECES + 160u * page + 4u * i);
    for (uint32_t s = from; s < from + 92u * STAR_COUNT; s += 92u) {
        int x0 = 4096, x1 = -4096, y0 = 4096, y1 = -4096, out = 0;
        for (uint32_t k = 8u; k < 40u; k += 8u) {
            const int x = (int16_t)psx_mod_read_half(s + k), y = (int16_t)psx_mod_read_half(s + k + 2u);
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        for (int i = 0; i < 49 && !out; ++i) out = !on_pieces(p, x0 - 1 + (x1 - x0 + 2) * (i % 7) / 6, y0 - 1 + (y1 - y0 + 2) * (i / 7) / 6);
        for (uint32_t k = 8u; out && k < 40u; k += 8u) psx_mod_write_word(s + k, 0);     /* no size; made anew each picture */
    }
    return 0;
}

static void settings_vblank(void) {
    ++s_now;
    if (s_now % 16u == 0u) {
        char textures[16];
        static int s_hd = 1;
        const int hd = !psx_mod_option_value("tomjerry.widescreen", "widescreen", "textures", textures, sizeof textures) || strcmp(textures, "original");
        if (hd != s_hd) psx_mod_set_hd_textures(NULL, s_hd = hd);
        tj_rooms_choose(!psx_mod_option_value("tomjerry.widescreen", "widescreen", "rooms", textures, sizeof textures) || strcmp(textures, "original"));
    }
    mine_apply();
    shake_pads();
    if (s_page != CLOSED && s_now - s_seen > 20u) page_close();    /* the menu went away */
    if (psx_mod_read_word(MENU_CODE_AT) != MENU_CODE) return;
    if (psx_mod_read_half(SCREEN_X) != 0u) psx_mod_write_half(SCREEN_X, 0u);
    if (psx_mod_read_half(SCREEN_Y) != 24u) psx_mod_write_half(SCREEN_Y, 24u);   /* the game's own start */
    /* the main menu's panel is painted again in five pieces; between two of them
     * (by 240, 312) a slit stayed, with what was there, and sparks under Tom's hand */
    if (psx_mod_read_word(0x80050EE4u) == 75u && psx_mod_read_word(0x80050EE0u) - 245u <= 3u) psx_mod_write_word(0x80050EE4u, 68u);
    for (uint32_t at = 0x80050F00u; at <= 0x80050F10u; at += 16u)
        if (psx_mod_read_word(at) == 240u && psx_mod_read_word(at + 4u) - 310u <= 80u) psx_mod_write_word(at, 246u);
    /* and between the first and the second, a hair wide */
    if (psx_mod_read_word(0x80050EE0u) == 245u && psx_mod_read_word(0x80050EF0u) == 240u) {
        psx_mod_write_word(0x80050EE0u, 248u);
        psx_mod_write_word(0x80050EF0u, 243u);
    }
    /* the options': over Tom's ear, between the third and the fifth */
    static const uint32_t k_ear[][3] = { { 0x80051178u, 310u, 285u }, { 0x80051188u, 310u, 291u }, { 0x8005118Cu, 286u, 272u } };
    if (psx_mod_read_word(k_ear[0][0]) == k_ear[0][1] && psx_mod_read_word(k_ear[0][0] + 4u) == 260u && psx_mod_read_word(k_ear[2][0]) == k_ear[2][1])
        for (int i = 0; i < 3; ++i) psx_mod_write_word(k_ear[i][0], k_ear[i][2]);
}

static void settings_activate(void) { psx_mod_set_settings_translator(translate); }

PSX_MOD_CONSTRUCTOR(psx_register_tomjerry_settings_plugin) {
    (void)psx_mod_register_activation_plugin("tomjerry.settings", settings_activate);
    psx_mod_option_live("tomjerry.widescreen", "widescreen", "textures");
    psx_mod_option_live("tomjerry.widescreen", "widescreen", "rooms");
    (void)psx_mod_register_vblank_plugin("tomjerry.settings", settings_vblank);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", 0x8004DEF0u, shake_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_PANEL, panel_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_TEXT, stars_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_LIST, list_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_ACTION, action_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_MOVE, move_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_P_BEGIN, pause_begin);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_PAUSED, paused_filter);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_DRAW, window_filter);
    tj_state_add_more(&s_own, sizeof s_own);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_P_TEXT, pause_text);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_P_READY, pause_ready);
    (void)psx_mod_register_function_filter_plugin("tomjerry.settings", FN_P_NEXT, local_draw);
}
