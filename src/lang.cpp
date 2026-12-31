#ifdef GEODE_IS_WINDOWS
#include <Windows.h>
#endif
#include "synca.hpp"
#include <array>
#include <fstream>
#include <unordered_map>

// LANGUAGES (v1.45.0): English, Russian, Romanian, Spanish, Turkish.
//
// Every label of the Synca menu goes through trLabel() / trText(). The text is looked up here (case and spacing do not
// matter); a text written in CAPITALS gets its translation in capitals. A text that is not in the table stays English (the long
// help pages, the changelog and the log lines are English only). Russian and Romanian use the Exo 2 font (it has Cyrillic and
// the Romanian comma letters), Spanish and Turkish keep Zhinsk, which has their letters.

namespace synca {

    namespace {
        struct Entry { char const* en; char const* t[4]; };   // ru, ro, es, tr

        constexpr Entry DICT[] = {
            // ---- tabs, groups, titles ----
            { "Basic", { "Основное", "De bază", "Básico", "Temel" } },
            { "Prediction", { "Прогноз", "Predicție", "Predicción", "Tahmin" } },
            { "Advanced", { "Продвинутое", "Avansat", "Avanzado", "Gelişmiş" } },
            { "Alt Assist", { "Альт-помощь", "Asistență alt", "Asistencia alt", "Alt yardım" } },
            { "Straight Flight", { "Прямой полёт", "Zbor drept", "Vuelo recto", "Düz uçuş" } },
            { "Click Graph", { "График кликов", "Grafic clicuri", "Gráfico de clics", "Tıklama grafiği" } },
            { "Stage Switch", { "Смена стадии", "Schimbare etapă", "Cambio de etapa", "Aşama değişimi" } },
            { "Per Level", { "Для уровня", "Per nivel", "Por nivel", "Seviye başına" } },
    { "Terminal", { "Терминал", "Terminal", "Terminal", "Terminal" } },
            { "Smart", { "Умное", "Inteligent", "Inteligente", "Akıllı" } },
            { "Visuals", { "Визуал", "Vizual", "Visual", "Görsel" } },
            { "Gamemodes", { "Режимы", "Moduri", "Modos", "Modlar" } },
            { "Orbs", { "Орбы", "Orbe", "Orbes", "Küreler" } },
            { "Keybinds", { "Клавиши", "Taste", "Teclas", "Tuşlar" } },
            { "Graph", { "График", "Grafic", "Gráfico", "Grafik" } },
            { "Path", { "Путь", "Traseu", "Ruta", "Yol" } },
            { "Studio", { "Студия", "Studio", "Estudio", "Stüdyo" } },
            { "Assist", { "Помощь", "Asistență", "Asistencia", "Yardım" } },
            { "Straight fly", { "Прямой полёт", "Zbor drept", "Vuelo recto", "Düz uçuş" } },
            { "Fun", { "Веселье", "Distracție", "Diversión", "Eğlence" } },
            { "Display", { "Экран", "Ecran", "Pantalla", "Ekran" } },
            { "General", { "Общее", "General", "General", "Genel" } },
            { "Tuning", { "Настройка", "Reglaje", "Ajuste", "Ayar" } },
            { "Assists", { "Помощники", "Asistențe", "Asistencias", "Yardımlar" } },
            { "More", { "Ещё", "Mai mult", "Más", "Daha fazla" } },
            { "Sections", { "Разделы", "Secțiuni", "Secciones", "Bölümler" } },
            { "Input", { "Ввод", "Intrare", "Entrada", "Giriş" } },
            { "Version", { "Версия", "Versiune", "Versión", "Sürüm" } },
            { "Smart prediction", { "Умное предсказание", "Predicție inteligentă", "Predicción inteligente", "Akıllı tahmin" } },
            { "Orb timing", { "Тайминг орбов", "Sincronizare orbe", "Tiempo de orbes", "Küre zamanlaması" } },
            { "Rhythm graph", { "График ритма", "Grafic de ritm", "Gráfico de ritmo", "Ritim grafiği" } },
            { "Path view", { "Вид пути", "Vizualizare traseu", "Vista de ruta", "Yol görünümü" } },
            { "Studio tools", { "Инструменты студии", "Unelte studio", "Herramientas", "Stüdyo araçları" } },
            { "Assist tuning", { "Настройка помощи", "Reglaj asistență", "Ajuste de asistencia", "Yardım ayarı" } },
            { "Search results", { "Результаты поиска", "Rezultate", "Resultados", "Arama sonuçları" } },
            { "Search settings...", { "Поиск настроек...", "Caută setări...", "Buscar ajustes...", "Ayar ara..." } },
            { "Tab help", { "Справка", "Ajutor", "Ayuda", "Yardım" } },
            { "Help", { "Справка", "Ajutor", "Ayuda", "Yardım" } },
            { "Socials", { "Соцсети", "Rețele", "Redes", "Sosyal" } },
            { "Changelog", { "Изменения", "Noutăți", "Cambios", "Değişiklikler" } },
            { "Configs", { "Конфиги", "Configurații", "Configs", "Ayarlar" } },
            { "Online", { "Онлайн", "Online", "En línea", "Çevrimiçi" } },
            { "Tutorial", { "Обучение", "Tutorial", "Tutorial", "Eğitim" } },
            { "Customize your experience.", { "Настрой всё под себя.", "Personalizează-ți experiența.", "Personaliza tu experiencia.", "Deneyimini kişiselleştir." } },
            { "Reset to Default", { "Сбросить", "Resetează", "Restablecer", "Varsayılana dön" } },
            { "Press again", { "Ещё раз", "Încă o dată", "Otra vez", "Tekrar bas" } },
            { "More", { "Ещё", "Mai mult", "Más", "Daha" } },
            { "Beautiful. Powerful. Yours.", { "Красиво. Мощно. Твоё.", "Frumos. Puternic. Al tău.", "Bonito. Potente. Tuyo.", "Güzel. Güçlü. Senin." } },
            { "Particle Effects", { "Частицы", "Efecte de particule", "Partículas", "Parçacık efektleri" } },
            { "Apply Theme", { "Применить тему", "Aplică tema", "Aplicar tema", "Temayı uygula" } },
            { "Search themes...", { "Поиск тем...", "Caută teme...", "Buscar temas...", "Tema ara..." } },
            { "Editor", { "Редактор", "Editor", "Editor", "Düzenleyici" } },
            { "Open the macro panel!", { "Открыть панель макросов!", "Deschide panoul de macro!", "¡Abre el panel de macros!", "Makro panelini aç!" } },
            { "Input buffer studio", { "Студия буфера ввода", "Studio buffer de intrare", "Estudio de búfer", "Giriş tamponu stüdyosu" } },
            { "Buffer", { "Буфер", "Buffer", "Búfer", "Tampon" } },
            { "Stage", { "Стадия", "Treaptă", "Nivel", "Kademe" } },
            { "Per mode", { "По режиму", "Pe mod", "Por modo", "Moda göre" } },
            { "Live status", { "Состояние", "Stare", "Estado", "Durum" } },
            // ---- buttons ----
            { "Save", { "Сохр.", "Salvează", "Guardar", "Kaydet" } },
            { "Load", { "Загр.", "Încarcă", "Cargar", "Yükle" } },
            { "Copy", { "Копир.", "Copiază", "Copiar", "Kopyala" } },
            { "Paste", { "Вставить", "Lipește", "Pegar", "Yapıştır" } },
            { "Paste code", { "Вставить код", "Lipește cod", "Pegar código", "Kodu yapıştır" } },
            { "Delete", { "Удалить", "Șterge", "Borrar", "Sil" } },
            { "Del", { "Удал.", "Șterge", "Borrar", "Sil" } },
            { "Download", { "Скачать", "Descarcă", "Descargar", "İndir" } },
            { "Like", { "Нравится", "Apreciez", "Me gusta", "Beğen" } },
            { "Unlike", { "Убрать", "Retrage", "Quitar", "Beğenme" } },
            { "Share", { "Поделиться", "Distribuie", "Compartir", "Paylaş" } },
            { "Unshare", { "Убрать", "Retrage", "Retirar", "Kaldır" } },
            { "Search", { "Поиск", "Caută", "Buscar", "Ara" } },
            { "Refresh", { "Обновить", "Reîncarcă", "Actualizar", "Yenile" } },
            { "Top", { "Топ", "Top", "Top", "En iyi" } },
            { "New", { "Новые", "Noi", "Nuevos", "Yeni" } },
            { "Local", { "Локально", "Local", "Local", "Yerel" } },
            { "Explore", { "Обзор", "Explorează", "Explorar", "Keşfet" } },
            { "Open", { "Открыть", "Deschide", "Abrir", "Aç" } },
            { "Reset", { "Сброс", "Resetează", "Reiniciar", "Sıfırla" } },
            { "Reset all", { "Сбросить всё", "Resetează tot", "Reiniciar todo", "Hepsini sıfırla" } },
            { "Replay", { "Повтор", "Din nou", "Repetir", "Tekrar" } },
            { "Rescan", { "Пересканировать", "Rescanează", "Reescanear", "Yeniden tara" } },
            { "Set key", { "Задать клавишу", "Setează tasta", "Asignar tecla", "Tuş ata" } },
            { "Undo / redo", { "Отменить / вернуть", "Anulează / refă", "Deshacer / rehacer", "Geri al / yinele" } },
            { "Check my setup", { "Проверить настройку", "Verifică setarea", "Revisar mi ajuste", "Ayarımı kontrol et" } },
            { "Apply the preset", { "Применить пресет", "Aplică presetarea", "Aplicar el preset", "Ön ayarı uygula" } },
            { "Apply the assist preset", { "Применить пресет помощи", "Aplică presetarea asistenței", "Aplicar el preset de asistencia", "Yardım ön ayarını uygula" } },
            { "Copy log", { "Копировать лог", "Copiază jurnalul", "Copiar registro", "Günlüğü kopyala" } },
            { "Copy the log (for a bug report)", { "Копировать лог (для отчёта)", "Copiază jurnalul (pentru raport)", "Copiar el registro (para un reporte)", "Günlüğü kopyala (hata raporu için)" } },
            { "Copy my setup", { "Копировать мою настройку", "Copiază setarea mea", "Copiar mi ajuste", "Ayarımı kopyala" } },
            { "Load a setup from the clipboard", { "Загрузить настройку из буфера", "Încarcă setarea din clipboard", "Cargar ajuste del portapapeles", "Panodan ayar yükle" } },
            { "Forget level", { "Забыть уровень", "Uită nivelul", "Olvidar nivel", "Seviyeyi unut" } },
            { "Console", { "Консоль", "Consolă", "Consola", "Konsol" } },
            // ---- presets ----
            { "Safe", { "Безопасно", "Sigur", "Seguro", "Güvenli" } },
            { "Balanced", { "Баланс", "Echilibrat", "Equilibrado", "Dengeli" } },
            { "Aggressive", { "Агрессивно", "Agresiv", "Agresivo", "Agresif" } },
            { "Performance", { "Производительность", "Performanță", "Rendimiento", "Performans" } },
            { "Built-in presets", { "Встроенные пресеты", "Presetări incluse", "Presets incluidos", "Hazır ön ayarlar" } },
            { "Assist preset", { "Пресет помощи", "Presetare asistență", "Preset de asistencia", "Yardım ön ayarı" } },
            { "Safe / balanced / aggressive presets", { "Пресеты: безопасно / баланс / агрессивно", "Presetări sigur / echilibrat / agresiv", "Presets seguro / equilibrado / agresivo", "Güvenli / dengeli / agresif ön ayarlar" } },
            { "Undo last preset", { "Отменить пресет", "Anulează presetarea", "Deshacer el preset", "Son ön ayarı geri al" } },
            { "Undo / redo the last preset", { "Отменить / вернуть пресет", "Anulează / refă presetarea", "Deshacer / rehacer el preset", "Son ön ayarı geri al / yinele" } },
            { "Setup", { "Настройка", "Setare", "Ajuste", "Kurulum" } },
            { "Setup check", { "Проверка настройки", "Verificare setare", "Revisión del ajuste", "Kurulum kontrolü" } },
            { "Setup code", { "Код настройки", "Cod de setare", "Código de ajuste", "Kurulum kodu" } },
            // ---- input / basic ----
            { "Low latency", { "Низкая задержка", "Latență mică", "Baja latencia", "Düşük gecikme" } },
            { "Robust saves", { "Надёжные спасения", "Salvări robuste", "Salvadas robustas", "Sağlam kurtarmalar" } },
            { "Ship buffering", { "Буфер для корабля", "Buffer pentru navă", "Búfer para la nave", "Gemi tamponu" } },
            { "Pause menu button", { "Кнопка в меню паузы", "Buton în meniul de pauză", "Botón en el menú de pausa", "Duraklatma menüsü düğmesi" } },
            { "Orb / portal prediction", { "Предсказание орбов / порталов", "Predicție orbe / portaluri", "Predicción de orbes / portales", "Küre / portal tahmini" } },
            { "Orb alignment", { "Выравнивание орбов", "Aliniere orbe", "Alineación de orbes", "Küre hizalama" } },
            { "Orb target lock", { "Фиксация орба", "Blocare țintă orb", "Fijar el orbe", "Küre hedef kilidi" } },
            { "Never move an orb click", { "Не сдвигать клик по орбу", "Nu muta clicul pe orb", "No mover un clic en orbe", "Küre tıklamasını asla kaydırma" } },
            { "Level memory", { "Память уровня", "Memoria nivelului", "Memoria del nivel", "Seviye hafızası" } },
            { "More time at deaths", { "Больше времени у смертей", "Mai mult timp la morți", "Más tiempo en muertes", "Ölümlerde daha fazla süre" } },
            { "Smart UFO", { "Умный НЛО", "OZN inteligent", "OVNI inteligente", "Akıllı UFO" } },
            { "Smart ball", { "Умный шар", "Bilă inteligentă", "Bola inteligente", "Akıllı top" } },
            { "Smart swing", { "Умный свинг", "Swing inteligent", "Swing inteligente", "Akıllı swing" } },
            { "Smart robot jumps", { "Умные прыжки робота", "Sărituri robot inteligente", "Saltos de robot inteligentes", "Akıllı robot zıplamaları" } },
            { "Smart spider flips", { "Умные перевороты паука", "Întoarceri păianjen inteligente", "Giros de araña inteligentes", "Akıllı örümcek dönüşleri" } },
            { "Avoid moving hazards", { "Избегать движущихся препятствий", "Evită obstacolele mobile", "Evitar peligros móviles", "Hareketli engellerden kaçın" } },
            { "Predict moving hazards", { "Предсказывать движущиеся препятствия", "Prezice obstacolele mobile", "Predecir peligros móviles", "Hareketli engelleri tahmin et" } },
            { "Learn moving hazards", { "Запоминать движущиеся препятствия", "Învață obstacolele mobile", "Aprender peligros móviles", "Hareketli engelleri öğren" } },
            { "Training hints", { "Подсказки для тренировки", "Indicii de antrenament", "Pistas de práctica", "Antrenman ipuçları" } },
            { "Wave safety margin", { "Запас для волны", "Marjă de siguranță val", "Margen de la onda", "Dalga güvenlik payı" } },
            { "Cube spam method", { "Метод спама кубом", "Metoda spam cub", "Método de spam del cubo", "Küp spam yöntemi" } },
            { "Assists in normal runs", { "Помощь в обычных забегах", "Asistențe în rulări normale", "Asistencias en partidas normales", "Normal denemelerde yardım" } },
            { "Allow assists in normal runs", { "Разрешить помощь в обычных забегах", "Permite asistențe în rulări normale", "Permitir asistencias en partidas normales", "Normal denemelerde yardıma izin ver" } },
            { "Death heatmap", { "Тепловая карта смертей", "Hartă a morților", "Mapa de muertes", "Ölüm ısı haritası" } },
            { "Ding on save", { "Звук при спасении", "Sunet la salvare", "Sonido al salvar", "Kurtarmada ses" } },
            { "Hide watermark", { "Скрыть водяной знак", "Ascunde filigranul", "Ocultar marca de agua", "Filigranı gizle" } },
            { "Performance mode", { "Режим производительности", "Mod performanță", "Modo rendimiento", "Performans modu" } },
            { "Explain inputs (debug)", { "Объяснять нажатия (отладка)", "Explică intrările (depanare)", "Explicar entradas (depuración)", "Girişleri açıkla (hata ayıklama)" } },
            { "Physics rate", { "Частота физики", "Rata fizicii", "Tasa de física", "Fizik hızı" } },
            // ---- gamemodes / orbs ----
            { "Max delay per gamemode", { "Макс. задержка по режиму", "Întârziere maximă pe mod", "Retraso máximo por modo", "Mod başına en fazla gecikme" } },
            { "Link all modes", { "Связать все режимы", "Leagă toate modurile", "Unir todos los modos", "Tüm modları bağla" } },
            { "Link all orbs", { "Связать все орбы", "Leagă toate orbele", "Unir todos los orbes", "Tüm küreleri bağla" } },
            { "Link orb values", { "Связать значения орбов", "Leagă valorile orbelor", "Unir valores de orbes", "Küre değerlerini bağla" } },
            { "Release ticks (0 = mode delay)", { "Тики отпускания (0 = задержка режима)", "Tick-uri eliberare (0 = întârzierea modului)", "Ticks de soltar (0 = retraso del modo)", "Bırakma tikleri (0 = mod gecikmesi)" } },
            { "Random window (from ... up to the max above)", { "Случайное окно (от ... до максимума выше)", "Fereastră aleatorie (de la ... până la max)", "Ventana aleatoria (desde ... hasta el máximo)", "Rastgele pencere (... ile yukarıdaki en fazla arası)" } },
            { "Random", { "Случайно", "Aleatoriu", "Aleatorio", "Rastgele" } },
            { "Use my per-gamemode delays", { "Мои задержки по режимам", "Folosește întârzierile mele pe mod", "Usar mis retrasos por modo", "Mod başına gecikmelerimi kullan" } },
            { "Cube delay", { "Задержка куба", "Întârziere cub", "Retraso del cubo", "Küp gecikmesi" } },
            { "Ship delay", { "Задержка корабля", "Întârziere navă", "Retraso de la nave", "Gemi gecikmesi" } },
            { "Ball delay", { "Задержка шара", "Întârziere bilă", "Retraso de la bola", "Top gecikmesi" } },
            { "UFO delay", { "Задержка НЛО", "Întârziere OZN", "Retraso del OVNI", "UFO gecikmesi" } },
            { "Wave delay", { "Задержка волны", "Întârziere val", "Retraso de la onda", "Dalga gecikmesi" } },
            { "Robot delay", { "Задержка робота", "Întârziere robot", "Retraso del robot", "Robot gecikmesi" } },
            { "Spider delay", { "Задержка паука", "Întârziere păianjen", "Retraso de la araña", "Örümcek gecikmesi" } },
            { "Swing delay", { "Задержка свинга", "Întârziere swing", "Retraso del swing", "Swing gecikmesi" } },
            { "Wave release", { "Отпускание волны", "Eliberare val", "Soltar la onda", "Dalga bırakma" } },
            { "Robot release", { "Отпускание робота", "Eliberare robot", "Soltar el robot", "Robot bırakma" } },
            { "Dash release", { "Отпускание рывка", "Eliberare dash", "Soltar el dash", "Atılma bırakma" } },
            { "Wave release window", { "Окно отпускания волны", "Fereastra eliberării valului", "Ventana de soltar la onda", "Dalga bırakma penceresi" } },
            { "Robot release window", { "Окно отпускания робота", "Fereastra eliberării robotului", "Ventana de soltar el robot", "Robot bırakma penceresi" } },
            { "Dash release window", { "Окно отпускания рывка", "Fereastra eliberării dash", "Ventana de soltar el dash", "Atılma bırakma penceresi" } },
            { "Yellow orb ticks", { "Тики жёлтого орба", "Tick-uri orb galben", "Ticks del orbe amarillo", "Sarı küre tikleri" } },
            { "Pink orb ticks", { "Тики розового орба", "Tick-uri orb roz", "Ticks del orbe rosa", "Pembe küre tikleri" } },
            { "Blue orb ticks", { "Тики синего орба", "Tick-uri orb albastru", "Ticks del orbe azul", "Mavi küre tikleri" } },
            { "Red orb ticks", { "Тики красного орба", "Tick-uri orb roșu", "Ticks del orbe rojo", "Kırmızı küre tikleri" } },
            { "Black orb ticks", { "Тики чёрного орба", "Tick-uri orb negru", "Ticks del orbe negro", "Siyah küre tikleri" } },
            { "Green orb ticks", { "Тики зелёного орба", "Tick-uri orb verde", "Ticks del orbe verde", "Yeşil küre tikleri" } },
            { "Spider orb ticks", { "Тики орба паука", "Tick-uri orb păianjen", "Ticks del orbe araña", "Örümcek küresi tikleri" } },
            { "Dash orb ticks", { "Тики орба рывка", "Tick-uri orb dash", "Ticks del orbe dash", "Atılma küresi tikleri" } },
            { "Orb dot", { "Точка орба", "Punct orb", "Punto del orbe", "Küre noktası" } },
            { "Orb confidence dot", { "Точка уверенности орба", "Punct de încredere orb", "Punto de confianza del orbe", "Küre güven noktası" } },
            { "Orb margin", { "Запас орба", "Marjă orb", "Margen del orbe", "Küre payı" } },
            { "Orb margin (ticks)", { "Запас орба (тики)", "Marjă orb (tick-uri)", "Margen del orbe (ticks)", "Küre payı (tik)" } },
            // ---- keybinds ----
            { "Keybind: open menu", { "Клавиша: открыть меню", "Tastă: deschide meniul", "Tecla: abrir el menú", "Tuş: menüyü aç" } },
            { "Keybind: change stage", { "Клавиша: сменить стадию", "Tastă: schimbă treapta", "Tecla: cambiar nivel", "Tuş: kademe değiştir" } },
            { "Keybind: buffer on / off", { "Клавиша: буфер вкл / выкл", "Tastă: buffer pornit / oprit", "Tecla: búfer sí / no", "Tuş: tampon açık / kapalı" } },
            { "Keybind: console", { "Клавиша: консоль", "Tastă: consolă", "Tecla: consola", "Tuş: konsol" } },
            { "Keybind: copy log", { "Клавиша: копировать лог", "Tastă: copiază jurnalul", "Tecla: copiar registro", "Tuş: günlüğü kopyala" } },
            { "Keybind: forget level", { "Клавиша: забыть уровень", "Tastă: uită nivelul", "Tecla: olvidar nivel", "Tuş: seviyeyi unut" } },
            { "Keybind: panic", { "Клавиша: паника", "Tastă: panică", "Tecla: pánico", "Tuş: panik" } },
            { "Keybind: path view", { "Клавиша: вид пути", "Tastă: vizualizare traseu", "Tecla: vista de ruta", "Tuş: yol görünümü" } },
            { "Keybind: wave direct input", { "Клавиша: прямой ввод волны", "Tastă: intrare directă val", "Tecla: entrada directa de onda", "Tuş: doğrudan dalga girişi" } },
            { "Open the menu", { "Открыть меню", "Deschide meniul", "Abrir el menú", "Menüyü aç" } },
            { "Change stage", { "Сменить стадию", "Schimbă treapta", "Cambiar nivel", "Kademe değiştir" } },
            { "Buffer on / off", { "Буфер вкл / выкл", "Buffer pornit / oprit", "Búfer sí / no", "Tampon açık / kapalı" } },
            { "Panic raw input", { "Паника: чистый ввод", "Panică: intrare brută", "Pánico: entrada pura", "Panik: ham giriş" } },
            { "Keys", { "Клавиши", "Taste", "Teclas", "Tuşlar" } },
            // ---- path ----
            { "Show predicted route", { "Показывать предсказанный путь", "Arată traseul prezis", "Mostrar la ruta prevista", "Tahmini yolu göster" } },
            { "Show route with no input", { "Путь без нажатия", "Traseu fără apăsare", "Ruta sin pulsar", "Basmadan yol" } },
            { "Show route after input", { "Путь после нажатия", "Traseu după apăsare", "Ruta tras pulsar", "Bastıktan sonra yol" } },
            { "Also draw my expected spam", { "Рисовать ожидаемый спам", "Desenează spamul așteptat", "Dibujar mi spam esperado", "Beklenen spamı da çiz" } },
            { "Show hold / let-go options", { "Варианты удержать / отпустить", "Opțiuni ține / eliberează", "Opciones mantener / soltar", "Tut / bırak seçenekleri" } },
            { "Show the planner's other routes", { "Другие пути планировщика", "Celelalte trasee ale planificatorului", "Otras rutas del planificador", "Planlayıcının diğer yolları" } },
            { "Plan my next jumps (1 s ahead)", { "Планировать прыжки (на 1 с вперёд)", "Planifică săriturile (1 s înainte)", "Planear mis saltos (1 s antes)", "Sonraki zıplamaları planla (1 sn)" } },
            { "Plan my next jumps (1 s)", { "Планировать прыжки (1 с)", "Planifică săriturile (1 s)", "Planear mis saltos (1 s)", "Zıplamaları planla (1 sn)" } },
            { "Path horizon", { "Дальность пути", "Orizont traseu", "Alcance de la ruta", "Yol ufku" } },
            { "Path refresh", { "Обновление пути", "Reîmprospătare traseu", "Refresco de ruta", "Yol yenileme" } },
            { "Path refresh (ms)", { "Обновление пути (мс)", "Reîmprospătare traseu (ms)", "Refresco de ruta (ms)", "Yol yenileme (ms)" } },
            { "Spam path length", { "Длина пути спама", "Lungime traseu spam", "Longitud de ruta de spam", "Spam yolu uzunluğu" } },
            { "Path view / predicted route", { "Вид пути / предсказанный путь", "Traseu / traseu prezis", "Vista de ruta / ruta prevista", "Yol görünümü / tahmini yol" } },
            { "Path hold limit", { "Предел удержания пути", "Limită de ținere traseu", "Límite de mantener la ruta", "Yol tutma sınırı" } },
            { "Path hold limit (ticks)", { "Предел удержания пути (тики)", "Limită de ținere traseu (tick-uri)", "Límite de mantener la ruta (ticks)", "Yol tutma sınırı (tik)" } },
            // ---- studio ----
            { "Color theme", { "Цветовая тема", "Temă de culori", "Tema de color", "Renk teması" } },
            { "Colour theme", { "Цветовая тема", "Temă de culori", "Tema de color", "Renk teması" } },
            { "Theme", { "Тема", "Temă", "Tema", "Tema" } },
            { "HUD position", { "Позиция HUD", "Poziție HUD", "Posición del HUD", "HUD konumu" } },
            { "HUD position / layout", { "Позиция / вид HUD", "Poziție / aranjare HUD", "Posición / diseño del HUD", "HUD konumu / düzeni" } },
            { "Auto assists", { "Автопомощь", "Asistențe automate", "Asistencias automáticas", "Otomatik yardımlar" } },
            { "Auto-on in levels with movers", { "Автовкл. в уровнях с движением", "Automat în niveluri cu obiecte mobile", "Auto en niveles con objetos móviles", "Hareketli seviyelerde otomatik aç" } },
            { "Hide the AUTO INPUTS ON text", { "Скрыть надпись AUTO INPUTS ON", "Ascunde textul AUTO INPUTS ON", "Ocultar el texto AUTO INPUTS ON", "AUTO INPUTS ON yazısını gizle" } },
            { "Auto tag: start / pause / end only", { "Метка: только старт / пауза / конец", "Etichetă: doar start / pauză / final", "Etiqueta: solo inicio / pausa / final", "Etiket: yalnız başlangıç / duraklama / son" } },
            { "Auto tag: start / pause / end", { "Метка: старт / пауза / конец", "Etichetă: start / pauză / final", "Etiqueta: inicio / pausa / final", "Etiket: başlangıç / duraklama / son" } },
            { "Auto tag opacity", { "Прозрачность метки", "Opacitate etichetă", "Opacidad de la etiqueta", "Etiket opaklığı" } },
            { "Auto tag opacity (%)", { "Прозрачность метки (%)", "Opacitate etichetă (%)", "Opacidad de la etiqueta (%)", "Etiket opaklığı (%)" } },
            { "Click bias", { "Сдвиг клика", "Deplasare clic", "Sesgo del clic", "Tıklama kayması" } },
            { "Swing look", { "Обзор свинга", "Privire swing", "Vista del swing", "Swing bakışı" } },
            { "Swing look (ticks)", { "Обзор свинга (тики)", "Privire swing (tick-uri)", "Vista del swing (ticks)", "Swing bakışı (tik)" } },
            { "Swing look-ahead", { "Обзор вперёд свинга", "Privire înainte swing", "Anticipación del swing", "Swing ileri bakış" } },
            { "Centre saves in the safe window", { "Спасения в середине окна", "Salvări în mijlocul ferestrei", "Salvadas en medio de la ventana", "Kurtarmaları güvenli pencerenin ortasına koy" } },
            { "Click catalogue (132 click kinds)", { "Каталог кликов (132 вида)", "Catalog de clicuri (132 tipuri)", "Catálogo de clics (132 tipos)", "Tıklama kataloğu (132 tür)" } },
            { "Click catalogue (132 kinds)", { "Каталог кликов (132 вида)", "Catalog de clicuri (132 tipuri)", "Catálogo de clics (132 tipos)", "Tıklama kataloğu (132 tür)" } },
            { "Path view: light trajectory", { "Путь: лёгкая траектория", "Traseu: traiectorie ușoară", "Ruta: trayectoria ligera", "Yol: hafif yörünge" } },
            { "GHOST SPEED TEST", { "ТЕСТ СКОРОСТИ ПРИЗРАКА", "TEST VITEZĂ FANTOMĂ", "PRUEBA DE VELOCIDAD DEL FANTASMA", "HAYALET HIZ TESTİ" } },
            { "TEST", { "ТЕСТ", "TEST", "PROBAR", "TEST" } },
            { "Frame-perfect care (measure windows)", { "Фреймперфекты (замер окон)", "Grijă frame-perfect (măsoară ferestre)", "Frame perfects (medir ventanas)", "Frame-perfect özeni (pencere ölç)" } },
            { "Frame-perfect care", { "Фреймперфекты", "Grijă frame-perfect", "Frame perfects", "Frame-perfect özeni" } },
            { "Ledge jumps: hold to the edge", { "Прыжки с края: держать до края", "Sărituri de pe margine: ține până la margine", "Saltos de borde: esperar al borde", "Kenar zıplamaları: kenara kadar tut" } },
            { "Click list", { "Список кликов", "Lista de clicuri", "Lista de clics", "Tıklama listesi" } },
            { "Language", { "Язык", "Limbă", "Idioma", "Dil" } },
            { "Adaptive buffer", { "Адаптивный буфер", "Buffer adaptiv", "Búfer adaptativo", "Uyarlanır tampon" } },
            { "Adaptive max", { "Адаптивный максимум", "Maxim adaptiv", "Máximo adaptativo", "Uyarlanır en fazla" } },
            { "Adaptive max (ticks)", { "Адаптивный максимум (тики)", "Maxim adaptiv (tick-uri)", "Máximo adaptativo (ticks)", "Uyarlanır en fazla (tik)" } },
            { "Extra buffer near my best %", { "Доп. буфер у лучшего %", "Buffer extra lângă cel mai bun %", "Búfer extra cerca de mi mejor %", "En iyi %'ime yakın ek tampon" } },
            { "Near-best extra", { "Доп. у лучшего", "Extra lângă record", "Extra cerca del récord", "Rekora yakın ek" } },
            { "Near-best extra (ticks)", { "Доп. у лучшего (тики)", "Extra lângă record (tick-uri)", "Extra cerca del récord (ticks)", "Rekora yakın ek (tik)" } },
            { "Performance guard", { "Защита производительности", "Protecție performanță", "Guardia de rendimiento", "Performans koruması" } },
            { "Guard limit", { "Предел защиты", "Limită protecție", "Límite de la guardia", "Koruma sınırı" } },
            { "Guard limit (ms)", { "Предел защиты (мс)", "Limită protecție (ms)", "Límite de la guardia (ms)", "Koruma sınırı (ms)" } },
            { "Own buffer for Player 2", { "Свой буфер для игрока 2", "Buffer propriu pentru jucătorul 2", "Búfer propio para el jugador 2", "Oyuncu 2 için ayrı tampon" } },
            { "My delays on every stage", { "Мои задержки на всех стадиях", "Întârzierile mele pe orice treaptă", "Mis retrasos en todos los niveles", "Her kademede gecikmelerim" } },
            { "Long-delay bypass (12+ frames)", { "Обход длинных задержек (12+ кадров)", "Ocolire întârzieri lungi (12+ cadre)", "Saltar retrasos largos (12+ frames)", "Uzun gecikme atlama (12+ kare)" } },
            { "Invert scroll wheel", { "Инвертировать колесо", "Inversează rotița", "Invertir la rueda", "Kaydırmayı ters çevir" } },
            { "This level (scan)", { "Этот уровень (скан)", "Acest nivel (scanare)", "Este nivel (escaneo)", "Bu seviye (tarama)" } },
            { "Show the next gamemode", { "Показывать следующий режим", "Arată modul următor", "Mostrar el siguiente modo", "Sonraki modu göster" } },
            { "Gamemode timeline", { "Хронология режимов", "Cronologia modurilor", "Línea de modos", "Mod zaman çizelgesi" } },
            { "Presets (save / load)", { "Пресеты (сохр. / загр.)", "Presetări (salvează / încarcă)", "Presets (guardar / cargar)", "Ön ayarlar (kaydet / yükle)" } },
            { "Progress stage bands", { "Стадии по прогрессу", "Trepte după progres", "Niveles por progreso", "İlerlemeye göre kademeler" } },
            { "Auto switch by level percent", { "Автосмена по проценту уровня", "Schimbare automată după procent", "Cambio automático por porcentaje", "Seviye yüzdesine göre otomatik geçiş" } },
            // ---- assist / wave ----
            { "Alternate assist", { "Альтернативная помощь", "Asistență alternativă", "Asistencia alternativa", "Alternatif yardım" } },
            { "Simple mode (only near death)", { "Простой режим (только у смерти)", "Mod simplu (doar lângă moarte)", "Modo simple (solo cerca de morir)", "Basit mod (yalnızca ölüme yakın)" } },
            { "Path follow (edges ride the route)", { "Следовать пути", "Urmează traseul", "Seguir la ruta", "Yolu takip et" } },
            { "Planner (routes with flips)", { "Планировщик (пути с переворотами)", "Planificator (trasee cu întoarceri)", "Planificador (rutas con giros)", "Planlayıcı (dönüşlü yollar)" } },
            { "Spam control (wave)", { "Контроль спама (волна)", "Control spam (val)", "Control de spam (onda)", "Spam kontrolü (dalga)" } },
            { "Wave direct input", { "Прямой ввод волны", "Intrare directă val", "Entrada directa de onda", "Doğrudan dalga girişi" } },
            { "Follow my CPS", { "Следовать моему CPS", "Urmează CPS-ul meu", "Seguir mis CPS", "CPS'imi takip et" } },
            { "Strict in tight corridors", { "Строго в узких коридорах", "Strict în coridoare înguste", "Estricto en pasillos estrechos", "Dar koridorlarda katı" } },
            { "Take over from", { "Вмешиваться от", "Preia de la", "Tomar el control desde", "Devral" } },
            { "Take over from CPS", { "Вмешиваться от CPS", "Preia de la CPS", "Tomar el control desde CPS", "Şu CPS'ten devral" } },
            { "Steady rhythm counts from", { "Ровный ритм от", "Ritm constant de la", "Ritmo constante desde", "Sabit ritim şuradan" } },
            { "Drift (ticks)", { "Дрейф (тики)", "Deriva (tick-uri)", "Deriva (ticks)", "Kayma (tik)" } },
            { "Drift up and down", { "Дрейф вверх и вниз", "Deriva sus și jos", "Deriva arriba y abajo", "Yukarı aşağı kayma" } },
            { "Fixed CPS band", { "Фиксированный CPS", "Bandă CPS fixă", "Banda de CPS fija", "Sabit CPS bandı" } },
            { "Fixed CPS band (0 = follow me)", { "Фиксированный CPS (0 = мой)", "Bandă CPS fixă (0 = urmează-mă)", "Banda de CPS fija (0 = seguirme)", "Sabit CPS bandı (0 = beni takip et)" } },
            { "Strict corridor", { "Строгий коридор", "Coridor strict", "Pasillo estricto", "Katı koridor" } },
            { "Strict corridor (t)", { "Строгий коридор (т)", "Coridor strict (t)", "Pasillo estricto (t)", "Katı koridor (t)" } },
            { "Full route, wide gaps", { "Полный путь, широкие проёмы", "Traseu complet, goluri largi", "Ruta completa, huecos anchos", "Tam yol, geniş boşluklar" } },
            { "Full route in gaps up to", { "Полный путь в проёмах до", "Traseu complet în goluri de până la", "Ruta completa en huecos hasta", "Şu boşluğa kadar tam yol" } },
            { "Human limit", { "Человеческий предел", "Limită umană", "Límite humano", "İnsan sınırı" } },
            { "Human limit (ticks)", { "Человеческий предел (тики)", "Limită umană (tick-uri)", "Límite humano (ticks)", "İnsan sınırı (tik)" } },
            { "CPS cap (fastest)", { "Предел CPS (быстрее всего)", "Plafon CPS (cel mai rapid)", "Tope de CPS (lo más rápido)", "CPS sınırı (en hızlı)" } },
            { "CPS cap (the most it plays)", { "Предел CPS (максимум)", "Plafon CPS (maxim)", "Tope de CPS (lo máximo)", "CPS sınırı (en fazla)" } },
            { "Stay off the walls (0 = off)", { "Держаться от стен (0 = выкл)", "Departe de pereți (0 = oprit)", "Lejos de las paredes (0 = no)", "Duvarlardan uzak dur (0 = kapalı)" } },
            { "Stay off the walls (t)", { "Держаться от стен (т)", "Departe de pereți (t)", "Lejos de las paredes (t)", "Duvarlardan uzak dur (t)" } },
            { "Zigzag room limit", { "Предел места зигзага", "Limită spațiu zigzag", "Límite de espacio del zigzag", "Zikzak alan sınırı" } },
            { "Zigzag room limit (t)", { "Предел места зигзага (т)", "Limită spațiu zigzag (t)", "Límite de espacio del zigzag (t)", "Zikzak alan sınırı (t)" } },
            { "Wave spam (clicks per second)", { "Спам волной (кликов в секунду)", "Spam val (clicuri pe secundă)", "Spam de onda (clics por segundo)", "Dalga spamı (saniyede tıklama)" } },
            { "Act when death within", { "Действовать, если смерть через", "Acționează când moartea e în", "Actuar si la muerte llega en", "Ölüm şu kadar yakınsa müdahale et" } },
            { "Act when death within (t)", { "Действовать при смерти через (т)", "Acționează la moarte în (t)", "Actuar si muere en (t)", "Ölüm şu sürede ise müdahale (t)" } },
            { "Max correction", { "Макс. поправка", "Corecție maximă", "Corrección máxima", "En fazla düzeltme" } },
            { "Minimum gain", { "Мин. выигрыш", "Câștig minim", "Ganancia mínima", "En az kazanç" } },
            { "Wave look", { "Обзор волны", "Privire val", "Vista de la onda", "Dalga bakışı" } },
            { "Wave look (ticks)", { "Обзор волны (тики)", "Privire val (tick-uri)", "Vista de la onda (ticks)", "Dalga bakışı (tik)" } },
            { "Wave look max", { "Макс. обзор волны", "Privire maximă val", "Vista máxima de la onda", "En fazla dalga bakışı" } },
            { "Wave look max (t)", { "Макс. обзор волны (т)", "Privire maximă val (t)", "Vista máxima de la onda (t)", "En fazla dalga bakışı (t)" } },
            { "Look grows in busy parts", { "Обзор растёт в сложных местах", "Privirea crește în părți aglomerate", "La vista crece en partes difíciles", "Yoğun yerlerde bakış uzar" } },
            { "Plan 2 edges ahead", { "Планировать 2 нажатия вперёд", "Planifică 2 apăsări înainte", "Planear 2 cambios antes", "2 geçişi önceden planla" } },
            { "Plan width", { "Ширина плана", "Lățime plan", "Ancho del plan", "Plan genişliği" } },
            { "Routes kept (beam)", { "Сохранённые пути", "Trasee păstrate", "Rutas guardadas", "Tutulan yollar" } },
            { "Route length", { "Длина пути", "Lungime traseu", "Longitud de ruta", "Yol uzunluğu" } },
            { "Route length (t)", { "Длина пути (т)", "Lungime traseu (t)", "Longitud de ruta (t)", "Yol uzunluğu (t)" } },
            { "Route margin", { "Запас пути", "Marjă traseu", "Margen de ruta", "Yol payı" } },
            { "Route margin (t)", { "Запас пути (т)", "Marjă traseu (t)", "Margen de ruta (t)", "Yol payı (t)" } },
            { "Safety margin", { "Запас безопасности", "Marjă de siguranță", "Margen de seguridad", "Güvenlik payı" } },
            { "Safe choices kept", { "Безопасных вариантов", "Alegeri sigure păstrate", "Opciones seguras guardadas", "Tutulan güvenli seçenekler" } },
            { "Survive timing jitter", { "Пережить разброс тайминга", "Rezistă la abaterea timpului", "Aguantar variación de tiempo", "Zamanlama sapmasına dayan" } },
            { "Keep the zigzag even", { "Ровный зигзаг", "Păstrează zigzagul egal", "Mantener el zigzag parejo", "Zikzakı düzgün tut" } },
            { "Even zigzag", { "Ровный зигзаг", "Zigzag egal", "Zigzag parejo", "Düzgün zikzak" } },
            { "Rhythm samples", { "Образцы ритма", "Mostre de ritm", "Muestras de ritmo", "Ritim örnekleri" } },
            { "Timing tolerance", { "Допуск тайминга", "Toleranță de timp", "Tolerancia de tiempo", "Zamanlama toleransı" } },
            { "Burst gap cutoff", { "Порог паузы серии", "Prag pauză rafală", "Corte de pausa de ráfaga", "Seri arası eşiği" } },
            { "Follow the route when stuck", { "Следовать пути, если застрял", "Urmează traseul când e blocat", "Seguir la ruta si está atascado", "Takılınca yolu izle" } },
            { "Adjust my real inputs", { "Править мои нажатия", "Ajustează apăsările mele", "Ajustar mis entradas", "Gerçek girişlerimi ayarla" } },
            { "Edges ahead", { "Нажатий вперёд", "Apăsări înainte", "Cambios por delante", "İleri geçişler" } },
            { "Alternate path length", { "Длина альт. пути", "Lungime traseu alternativ", "Longitud de ruta alternativa", "Alternatif yol uzunluğu" } },
            { "Room levels", { "Уровни места", "Niveluri de spațiu", "Niveles de espacio", "Alan seviyeleri" } },
            { "Supported modes", { "Поддерживаемые режимы", "Moduri suportate", "Modos admitidos", "Desteklenen modlar" } },
            { "In wave", { "В волне", "În val", "En onda", "Dalgada" } },
            { "In ship", { "В корабле", "În navă", "En nave", "Gemide" } },
            { "In ball", { "В шаре", "În bilă", "En bola", "Topta" } },
            { "In UFO", { "В НЛО", "În OZN", "En OVNI", "UFO'da" } },
            { "In swing", { "В свинге", "În swing", "En swing", "Swing'de" } },
            { "In spider", { "В пауке", "În păianjen", "En araña", "Örümcekte" } },
            // ---- straight fly / ship guard ----
            { "Gap centering (straight fly)", { "Центровка в проёме (прямой полёт)", "Centrare în gol (zbor drept)", "Centrado en hueco (vuelo recto)", "Boşlukta ortalama (düz uçuş)" } },
            { "Gap centering (straight fly, 1-block gaps)", { "Центровка в проёме (1 блок)", "Centrare în gol (1 bloc)", "Centrado en hueco (1 bloque)", "Boşlukta ortalama (1 blok)" } },
            { "Straight fly (1-block gaps)", { "Прямой полёт (проёмы в 1 блок)", "Zbor drept (goluri de 1 bloc)", "Vuelo recto (huecos de 1 bloque)", "Düz uçuş (1 blokluk boşluk)" } },
            { "BEST SHIP SETTINGS", { "Лучшие настройки корабля", "Cele mai bune setări navă", "Mejores ajustes de nave", "En iyi gemi ayarları" } },
            { "Best ship settings are on", { "Лучшие настройки корабля включены", "Cele mai bune setări navă sunt active", "Mejores ajustes de nave activados", "En iyi gemi ayarları açık" } },
            { "WHY YOU DIED", { "Почему ты умер", "De ce ai murit", "Por qué moriste", "Neden öldün" } },
            { "Reasons in the terminal", { "Причины в терминале", "Motive în terminal", "Motivos en la terminal", "Nedenler terminalde" } },
            { "Late click hints", { "Подсказки о поздних кликах", "Sfaturi clicuri târzii", "Avisos de clics tardíos", "Geç tıklama ipuçları" } },
            { "Center me in 1-block gaps", { "Центрировать в проёмах в 1 блок", "Centrează-mă în goluri de 1 bloc", "Centrarme en huecos de 1 bloque", "1 blokluk boşlukta ortala" } },
            { "Center strength", { "Сила центровки", "Forța centrării", "Fuerza de centrado", "Ortalama gücü" } },
            { "Gap size", { "Размер проёма", "Mărime gol", "Tamaño del hueco", "Boşluk boyutu" } },
            { "Dead zone", { "Мёртвая зона", "Zonă moartă", "Zona muerta", "Ölü bölge" } },
            { "Dead zone (ticks)", { "Мёртвая зона (тики)", "Zonă moartă (tick-uri)", "Zona muerta (ticks)", "Ölü bölge (tik)" } },
            { "Ship guard (tight ship corridors)", { "Страж корабля (узкие коридоры)", "Gardă navă (coridoare înguste)", "Guardia de nave (pasillos estrechos)", "Gemi koruması (dar koridorlar)" } },
            { "Ship guard (tight ship parts)", { "Страж корабля (узкие места)", "Gardă navă (părți înguste)", "Guardia de nave (partes estrechas)", "Gemi koruması (dar yerler)" } },
            { "Switch the ship for me", { "Переключать корабль за меня", "Comută nava pentru mine", "Cambiar la nave por mí", "Gemiyi benim için değiştir" } },
            { "From level", { "С уровня", "De la nivel", "Desde el nivel", "Seviyeden" } },
            { "To level", { "До уровня", "Până la nivel", "Hasta el nivel", "Seviyeye" } },
            { "From level (%)", { "С уровня (%)", "De la nivel (%)", "Desde el nivel (%)", "Seviyeden (%)" } },
            { "To level (%)", { "До уровня (%)", "Până la nivel (%)", "Hasta el nivel (%)", "Seviyeye (%)" } },
            // ---- fun / display ----
            { "Effects", { "Эффекты", "Efecte", "Efectos", "Efektler" } },
            { "Sounds and flashes", { "Звуки и вспышки", "Sunete și flash-uri", "Sonidos y destellos", "Sesler ve parlamalar" } },
            { "On-screen info (left side)", { "Информация на экране (слева)", "Info pe ecran (stânga)", "Info en pantalla (izquierda)", "Ekran bilgisi (sol)" } },
            { "Text and look", { "Текст и вид", "Text și aspect", "Texto y aspecto", "Yazı ve görünüm" } },
            { "Menu look", { "Вид меню", "Aspectul meniului", "Aspecto del menú", "Menü görünümü" } },
            { "Watermark", { "Водяной знак", "Filigran", "Marca de agua", "Filigran" } },
            { "Console panel", { "Панель консоли", "Panou consolă", "Panel de consola", "Konsol paneli" } },
            { "Picture (the whole game)", { "Картинка (вся игра)", "Imagine (tot jocul)", "Imagen (todo el juego)", "Görüntü (tüm oyun)" } },
            { "Adjust the picture", { "Настроить картинку", "Ajustează imaginea", "Ajustar la imagen", "Görüntüyü ayarla" } },
            { "Brightness", { "Яркость", "Luminozitate", "Brillo", "Parlaklık" } },
            { "Contrast", { "Контраст", "Contrast", "Contraste", "Kontrast" } },
            { "Gamma", { "Гамма", "Gamma", "Gamma", "Gama" } },
            { "Digital vibrance", { "Цифровая яркость цвета", "Vivacitate digitală", "Viveza digital", "Dijital canlılık" } },
            { "Hue", { "Оттенок", "Nuanță", "Tono", "Ton" } },
            { "Only on my monitor", { "Только на моём мониторе", "Doar pe monitorul meu", "Solo en mi monitor", "Yalnızca monitörümde" } },
            { "Where the colours are applied", { "Где применяются цвета", "Unde se aplică culorile", "Dónde se aplican los colores", "Renkler nereye uygulanır" } },
            { "Saved for the next start (PC)", { "Сохранено до следующего запуска (ПК)", "Salvat pentru pornirea următoare (PC)", "Guardado para el próximo inicio (PC)", "Sonraki açılış için kaydedildi (PC)" } },
            { "Choose your", { "Выберите", "Alege", "Elige tu", "Seç" } },
            { "Pick your", { "Выберите", "Alege", "Elige tu", "Seç" } },
            { "Stay in", { "Остаться в", "Rămâi în", "Quedarse en", "Kal" } },
            { "Training", { "Тренировка", "Antrenament", "Práctica", "Antrenman" } },
            // ---- configs window ----
            { "Save your current setup", { "Сохранить текущую настройку", "Salvează setarea curentă", "Guarda tu ajuste actual", "Mevcut ayarını kaydet" } },
            { "Online configs need a server", { "Онлайн-конфигам нужен сервер", "Configurațiile online au nevoie de server", "Las configs en línea necesitan un servidor", "Çevrimiçi ayarlar sunucu ister" } },
            { "Server", { "Сервер", "Server", "Servidor", "Sunucu" } },
            { "CONFIGS: saved setups and the online list", { "КОНФИГИ: сохранённые и онлайн", "CONFIGURAȚII: salvate și lista online", "CONFIGS: guardadas y la lista en línea", "AYARLAR: kayıtlı ve çevrimiçi liste" } },
            // ---- Online (v1.78.0) ----
            { "Online", { "Онлайн", "Online", "En línea", "Çevrimiçi" } },
            { "ONLINE: configs, macros and profiles to share", { "ОНЛАЙН: конфиги, макросы и профили", "ONLINE: configurații, macro-uri, profiluri", "EN LÍNEA: configs, macros y perfiles", "ÇEVRİMİÇİ: ayarlar, makrolar, profiller" } },
            { "Macros", { "Макросы", "Macro-uri", "Macros", "Makrolar" } },
            { "Profiles", { "Профили", "Profiluri", "Perfiles", "Profiller" } },
            { "Browse", { "Обзор", "Răsfoiește", "Explorar", "Göz at" } },
            { "Downloaded", { "Скачанные", "Descărcate", "Descargados", "İndirilenler" } },
            { "Publish", { "Опубликовать", "Publică", "Publicar", "Yayınla" } },
            { "Unpublish", { "Снять", "Retrage", "Retirar", "Kaldır" } },
            { "Report", { "Жалоба", "Raportează", "Denunciar", "Bildir" } },
            { "Newest", { "Новые", "Cele mai noi", "Más nuevos", "En yeni" } },
            { "Most downloaded", { "Популярные", "Cele mai descărcate", "Más descargados", "En çok indirilen" } },
            { "This version", { "Эта версия", "Această versiune", "Esta versión", "Bu sürüm" } },
            { "All versions", { "Все версии", "Toate versiunile", "Todas las versiones", "Tüm sürümler" } },
            { "Apply", { "Применить", "Aplică", "Aplicar", "Uygula" } },
            { "Confirm apply", { "Точно применить", "Confirmă aplicarea", "Confirmar", "Uygulamayı onayla" } },
            { "Import", { "Импорт", "Importă", "Importar", "İçe aktar" } },
            { "Confirm import", { "Точно импорт", "Confirmă importul", "Confirmar importación", "Aktarımı onayla" } },
            { "Confirm publish", { "Точно опубликовать", "Confirmă publicarea", "Confirmar publicación", "Yayını onayla" } },
            { "Undo", { "Отменить", "Anulează", "Deshacer", "Geri al" } },
            { "Retry", { "Повторить", "Reîncearcă", "Reintentar", "Tekrar dene" } },
            { "Cancel", { "Отмена", "Anulează", "Cancelar", "İptal" } },
            { "Online needs a server", { "Онлайну нужен сервер", "Online are nevoie de server", "En línea necesita un servidor", "Çevrimiçi sunucu ister" } },
            // ---- misc labels ----
            { "On", { "Вкл", "Pornit", "Sí", "Açık" } },
            { "Off", { "Выкл", "Oprit", "No", "Kapalı" } },
            { "Normal", { "Обычный", "Normal", "Normal", "Normal" } },
            { "Clean", { "Чистый", "Curat", "Limpio", "Temiz" } },
            { "Full", { "Полный", "Complet", "Completo", "Tam" } },
            { "Own", { "Своё", "Propriu", "Propio", "Kendi" } },
            { "Touch", { "Касание", "Atingere", "Toque", "Dokunma" } },
            { "Tools", { "Инструменты", "Unelte", "Herramientas", "Araçlar" } },
            { "Preset", { "Пресет", "Presetare", "Preset", "Ön ayar" } },
            { "Death heatmap ", { "Тепловая карта смертей", "Hartă a morților", "Mapa de muertes", "Ölüm ısı haritası" } },
            { "It is an assist tool: do not use it where assists are not allowed.", { "Это инструмент помощи: не используйте его там, где помощь запрещена.", "Este o unealtă de asistență: nu o folosi unde asistențele nu sunt permise.", "Es una herramienta de asistencia: no la uses donde no se permiten.", "Bu bir yardım aracıdır: yardımın yasak olduğu yerde kullanma." } },
            { "Updates, tips and the people who make the mod better. Follow along or say hi.", { "Новости, советы и люди, которые делают мод лучше. Следите или напишите.", "Noutăți, sfaturi și oamenii care fac modul mai bun. Urmărește-ne sau salută.", "Novedades, consejos y la gente que mejora el mod. Síguenos o saluda.", "Güncellemeler, ipuçları ve modu geliştirenler. Takip et ya da selam ver." } },
        };

        std::string norm(std::string_view s) {
            std::string out;
            out.reserve(s.size());
            bool space = false;
            for (char c : s) {
                if (c == ' ' || c == '\t' || c == '\n') {
                    space = !out.empty();
                    continue;
                }
                if (space) out.push_back(' ');
                space = false;
                out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            return out;
        }

        std::unordered_map<std::string, int> const& index() {
            static std::unordered_map<std::string, int> map = [] {
                std::unordered_map<std::string, int> m;
                for (int i = 0; i < static_cast<int>(sizeof(DICT) / sizeof(DICT[0])); ++i) m.emplace(norm(DICT[i].en), i);
                return m;
            }();
            return map;
        }

        bool allCaps(std::string_view s) {
            bool letter = false;
            for (char c : s) {
                if (c >= 'a' && c <= 'z') return false;
                if (c >= 'A' && c <= 'Z') letter = true;
            }
            return letter;
        }

        // UTF-8 to upper case for the letters these five languages use
        std::string upper(std::string const& s, int language) {
            std::string out;
            size_t i = 0;
            auto put = [&](uint32_t cp) {
                if (cp < 0x80) out.push_back(static_cast<char>(cp));
                else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                else { out.push_back(static_cast<char>(0xE0 | (cp >> 12))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
            };
            while (i < s.size()) {
                unsigned char c = static_cast<unsigned char>(s[i]);
                uint32_t cp;
                int len;
                if (c < 0x80) { cp = c; len = 1; }
                else if ((c >> 5) == 6 && i + 1 < s.size()) { cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F); len = 2; }
                else if ((c >> 4) == 14 && i + 2 < s.size()) { cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) | (static_cast<unsigned char>(s[i + 2]) & 0x3F); len = 3; }
                else { cp = c; len = 1; }
                i += static_cast<size_t>(len);
                if (cp >= 'a' && cp <= 'z') cp = (language == LANG_TR && cp == 'i') ? 0x130 : cp - 32;
                else if (cp == 0x131) cp = 'I';                                   // Turkish dotless i
                else if (cp >= 0xE0 && cp <= 0xFE && cp != 0xF7) cp -= 32;        // Latin-1
                // Latin Extended-A: upper / lower pairs; the lower letter is the odd one in 0100-0137 and 014A-0177, the even one in
                // 0139-0148 and 0179-017E (ł ń ň ľ ź ż ž)
                else if (((cp >= 0x100 && cp <= 0x137) || (cp >= 0x14A && cp <= 0x177)) && (cp & 1) && cp != 0x131) cp -= 1;
                else if (((cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E)) && !(cp & 1)) cp -= 1;
                else if (cp == 0x491) cp = 0x490;                                // Ukrainian ґ
                else if (cp == 0x219 || cp == 0x21B) cp -= 1;                     // Romanian ș ț
                else if (cp >= 0x430 && cp <= 0x44F) cp -= 32;                    // Cyrillic а-я
                else if (cp >= 0x450 && cp <= 0x45F) cp -= 80;                    // ё and friends
                put(cp);
            }
            return out;
        }

        int g_language = -1;

        struct LanguageInfo {
            char const* code;      // file name: resources/lang-<code>.txt
            char const* english;   // the value of the "language" setting
            char const* native;    // what the LANGUAGE tab shows
            int dictColumn;        // the built-in table's column (ru 0, ro 1, es 2, tr 3), -1 none
        };
        constexpr LanguageInfo LANGUAGES[LANG_COUNT] = {
            { "en", "English", "English", -1 },
            { "ru", "Russian", "Русский", 0 },
            { "es", "Spanish", "Español (España)", 2 },
            { "pl", "Polish", "Polski", -1 },
            { "de", "German", "Deutsch", -1 },
            { "pt-BR", "Portuguese (Brazil)", "Português (Brasil)", -1 },
            { "fr", "French", "Français", -1 },
            { "es-419", "Spanish (Latin America)", "Español (Latinoamérica)", 2 },
            { "fi", "Finnish", "Suomi", -1 },
            { "cs", "Czech", "Čeština", -1 },
            { "uk", "Ukrainian", "Українська", -1 },
            { "tr", "Turkish", "Türkçe", 3 },
            { "sv", "Swedish", "Svenska", -1 },
            { "it", "Italian", "Italiano", -1 },
            { "nl", "Dutch", "Nederlands", -1 },
            { "no", "Norwegian", "Norsk", -1 },
            { "da", "Danish", "Dansk", -1 },
            { "ro", "Romanian", "Română", 1 },
        };

        // LANGUAGE FILES: resources/lang-<code>.txt, one "English text = translation" per line (# starts a comment). A file is read once,
        // the first time its language is used. A text that is in neither the file nor the built-in table stays English.
        std::array<std::unordered_map<std::string, std::string>, LANG_COUNT> g_files;
        std::array<bool, LANG_COUNT> g_loaded {};

        void loadLanguageFile(int language) {
            if (language < 0 || language >= LANG_COUNT || g_loaded[language]) return;
            g_loaded[language] = true;
            auto path = synca::compat::resourcesDir() / fmt::format("lang-{}.txt", LANGUAGES[language].code);
            std::ifstream in(path, std::ios::binary);
            if (!in) return;
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line.erase(0, 3);   // a UTF-8 mark at the start
                if (line.empty() || line[0] == '#') continue;
                size_t eq = line.find(" => "), wide = 4;   // (" => " where the English text has a " = " of its own)
                if (eq == std::string::npos) eq = line.find(" = "), wide = 3;
                if (eq == std::string::npos) continue;
                std::string key = norm(line.substr(0, eq));
                std::string value = line.substr(eq + wide);
                while (!value.empty() && value.back() == ' ') value.pop_back();
                // "\n" in a translation is a line break (the key is written on one line: spaces and breaks count the same)
                for (size_t at = value.find("\\n"); at != std::string::npos; at = value.find("\\n", at + 1)) value.replace(at, 2, "\n");
                if (!key.empty() && !value.empty()) g_files[language][key] = value;
            }
        }

        int languageFromSetting(std::string const& value) {
            for (int i = 0; i < LANG_COUNT; ++i) {
                if (value == LANGUAGES[i].english) return i;
            }
            return -1;
        }
    }

    char const* languageCode(int language) { return LANGUAGES[std::clamp(language, 0, LANG_COUNT - 1)].code; }
    char const* languageNative(int language) { return LANGUAGES[std::clamp(language, 0, LANG_COUNT - 1)].native; }
    char const* languageEnglish(int language) { return LANGUAGES[std::clamp(language, 0, LANG_COUNT - 1)].english; }

    int systemLanguage() {
#ifdef GEODE_IS_WINDOWS
        LANGID id = GetUserDefaultUILanguage();
        int primary = id & 0x3FF;
        int sub = id >> 10;
        switch (primary) {
            case 0x19: return LANG_RU;
            case 0x0A: return sub == 0x01 || sub == 0x03 ? LANG_ES : LANG_ES_LA;   // 0x0409 / 0x0C0A = Spain, everything else Latin America
            case 0x15: return LANG_PL;
            case 0x07: return LANG_DE;
            case 0x16: return LANG_PT;
            case 0x0C: return LANG_FR;
            case 0x0B: return LANG_FI;
            case 0x05: return LANG_CS;
            case 0x22: return LANG_UK;
            case 0x1F: return LANG_TR;
            case 0x1D: return LANG_SV;
            case 0x10: return LANG_IT;
            case 0x13: return LANG_NL;
            case 0x14: return LANG_NO;
            case 0x06: return LANG_DA;
            case 0x18: return LANG_RO;
            default: return LANG_EN;
        }
#else
        return LANG_EN;
#endif
    }

    int uiLanguage() {
        if (g_language < 0) {
            auto value = Mod::get()->getSettingValue<std::string>("language");
            int picked = languageFromSetting(value);
            g_language = picked >= 0 ? picked : systemLanguage();
        }
        return g_language;
    }

    bool uiLanguageIsAuto() {
        return languageFromSetting(Mod::get()->getSettingValue<std::string>("language")) < 0;
    }

    void setUiLanguage(int language) {
        language = std::clamp(language, 0, LANG_COUNT - 1);
        Mod::get()->setSettingValue<std::string>("language", LANGUAGES[language].english);
        g_language = language;
    }

    void setUiLanguageAuto() {
        Mod::get()->setSettingValue<std::string>("language", "Auto");
        g_language = -1;
    }

    void forgetUiLanguage() {
        g_language = -1;
    }

    bool languageNeedsExo() {
        // Zhinsk has every Latin letter these languages use; only Cyrillic and the Romanian comma letters need Exo 2
        int language = uiLanguage();
        return language == LANG_RU || language == LANG_UK || language == LANG_RO;
    }

    int languageCoverage(int language) {
        if (language <= LANG_EN || language >= LANG_COUNT) return static_cast<int>(sizeof(DICT) / sizeof(DICT[0]));
        loadLanguageFile(language);
        int count = static_cast<int>(g_files[language].size());
        if (language == LANG_ES_LA) {
            loadLanguageFile(LANG_ES);
            for (auto const& [key, value] : g_files[LANG_ES]) {
                if (!g_files[language].contains(key)) ++count;
            }
        }
        if (LANGUAGES[language].dictColumn >= 0) {
            for (auto const& e : DICT) {
                if (!g_files[language].contains(norm(e.en))) ++count;
            }
        }
        return count;
    }

    void (*trMissing)(std::string_view) = nullptr;

    std::string trText(std::string_view english) {
        int language = uiLanguage();
        if (language == LANG_EN || english.empty()) return std::string(english);
        loadLanguageFile(language);
        std::string key = norm(english);
        std::string out;
        auto const& file = g_files[language];
        if (auto hit = file.find(key); hit != file.end()) {
            out = hit->second;
        }
        else if (language == LANG_ES_LA && (loadLanguageFile(LANG_ES), g_files[LANG_ES].contains(key))) {
            // Latin American Spanish keeps its own words in its file; everything else comes from the Spanish file
            out = g_files[LANG_ES].at(key);
        }
        else if (LANGUAGES[language].dictColumn >= 0) {
            auto const& map = index();
            auto it = map.find(key);
            if (it == map.end()) {
                if (trMissing) trMissing(english);
                return std::string(english);
            }
            out = DICT[it->second].t[LANGUAGES[language].dictColumn];
        }
        else {
            if (trMissing) trMissing(english);
            return std::string(english);
        }
        return allCaps(english) ? upper(out, language) : out;
    }

    std::string upperText(std::string const& text) {
        return upper(text, uiLanguage());
    }

    // v1.69.3 WHITE THEMES: a theme whose colours are pale (a black-and-white picture or video from your folder) keeps its colours, and
    // Synca's light text turns dark ink so it can be read on the light panels
    bool whiteTheme() {
        return studio.themeIndex == THEME_LOCAL && ::synca::lt::g_localSat < 0.5f;
    }
    static ccColor3B inked(ccColor3B c) {
        int lo = std::min({ c.r, c.g, c.b });
        if (!whiteTheme() || lo < 150) return c;
        return { 34, 22, 44 };
    }

    static CCLabelBMFont* marked(CCLabelBMFont* l) {
        if (!l) return l;
        l->setUserFlag("synca-ink", true);
        if (whiteTheme()) l->setColor({ 255, 255, 255 });   // (setColor below inks it)
        return l;
    }

    CCLabelBMFont* trLabel(char const* text, char const* font) {
        return marked(CCLabelBMFont::create(trText(text ? text : "").c_str(), font));
    }

    CCLabelBMFont* trLabel(std::string const& text, char const* font) {
        return marked(CCLabelBMFont::create(trText(text).c_str(), font));
    }
}

#include <Geode/modify/CCLabelBMFont.hpp>
class $modify(SyncaInkLabel, cocos2d::CCLabelBMFont) {
    void setColor(cocos2d::ccColor3B const& color) {
        if (this->getUserFlag("synca-ink")) {
            cocos2d::CCLabelBMFont::setColor(synca::inked(color));
            return;
        }
        cocos2d::CCLabelBMFont::setColor(color);
    }

    // v1.70.3 OUTLINE: dark ink on a white theme gets a light rim (drawn 4 times around it), so it reads on the dark parts too
    void visit() {
        // v1.70.8: EVERY Synca text has a thin outline (0.6): light text a dark rim, dark text a light rim
        if (!this->isVisible() || !this->getUserFlag("synca-ink") || this->getOpacity() == 0) {
            cocos2d::CCLabelBMFont::visit();
            return;
        }
        auto ink = this->getColor();
        float luma = 0.3f * ink.r + 0.59f * ink.g + 0.11f * ink.b;
        cocos2d::CCLabelBMFont::setColor(luma > 128.f ? cocos2d::ccColor3B { 22, 10, 30 } : cocos2d::ccColor3B { 250, 246, 252 });
        float o = 0.6f;
        for (auto d : { cocos2d::CCPoint(o, o), cocos2d::CCPoint(-o, o), cocos2d::CCPoint(o, -o), cocos2d::CCPoint(-o, -o) }) {
            kmGLPushMatrix();
            kmGLTranslatef(d.x, d.y, 0.f);
            cocos2d::CCLabelBMFont::visit();
            kmGLPopMatrix();
        }
        cocos2d::CCLabelBMFont::setColor(ink);
        cocos2d::CCLabelBMFont::visit();
    }
};

// a language picked in Geode's own mod settings is used from the next label on
$on_mod(Loaded) {
    geode::listenForSettingChanges<std::string>("language", [](std::string) { synca::forgetUiLanguage(); });
}
