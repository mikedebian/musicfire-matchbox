#include "menudata.h"
static const mm_menu_def menu_105_0_0[] = {
    { "Previous\tAlt+left arrow", 32854, 0, NULL, 0 },
    { "Record", 32855, 0, NULL, 0 },
    { "Play\tCtrl+P", 32856, 0, NULL, 0 },
    { "Pause\tPause", 32857, 0, NULL, 0 },
    { "Stop\tCtrl+S", 32858, 0, NULL, 0 },
    { "Next\tAlt+right arrow", 32859, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Seek backward\tAlt+Shift+left arrow", 32860, 0, NULL, 0 },
    { "Seek forward\tAlt+Shift+right arrow", 32861, 0, NULL, 0 },
    { "Skip back songs", 32862, 0, NULL, 0 },
    { "Skip forward songs", 32863, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Increase Volume\tAlt+up arrow", 32864, 0, NULL, 0 },
    { "Decrease Volume\tAlt+down arrow", 32865, 0, NULL, 0 },
    { "Mute\tCtrl+M", 32866, 0, NULL, 0 },
};
static const mm_menu_def menu_105_0_1[] = {
    { "&Once", 32870, 0, NULL, 0 },
    { "&Repeat", 32871, 0, NULL, 0 },
};
static const mm_menu_def menu_105_0_2[] = {
    { "Reorder by &Album/Track", 32868, 0, NULL, 0 },
    { "&Shuffle", 32869, 0, NULL, 0 },
};
static const mm_menu_def menu_105_0[] = {
    { "&Play Control", 0, 0, menu_105_0_0, sizeof menu_105_0_0 / sizeof menu_105_0_0[0] },
    { "Play &Cycle", 0, 0, menu_105_0_1, sizeof menu_105_0_1 / sizeof menu_105_0_1[0] },
    { "Play Re&ordering", 0, 0, menu_105_0_2, sizeof menu_105_0_2 / sizeof menu_105_0_2[0] },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Equalizer...", 32914, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Settings...", 32936, 0, NULL, 0 },
};
static const mm_menu_def menu_105_1[] = {
    { "&Open Music...", 32937, 0, NULL, 0 },
    { "&AutoDJ...\tCtrl+D", 32902, 0, NULL, 0 },
    { "&Save Playlist...", 32903, 0, NULL, 0 },
    { "&Clear Playlist", 32904, 0, NULL, 0 },
};
static const mm_menu_def menu_105_2[] = {
    { "&New Music Library...", 32878, 0, NULL, 0 },
    { "&Open Music Library...", 32879, 0, NULL, 0 },
    { "&Save Music Library As...", 32880, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Clear Music Library", 32881, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "E&xport Music Library...", 32882, 0, NULL, 0 },
    { "&Import Music Library...", 32883, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Add New Track(s) to Music Library...", 32884, 0, NULL, 0 },
    { "&Delete Track(s)", 32885, 0, NULL, 0 },
    { "&Edit Track Tag(s)...", 32886, 0, NULL, 0 },
    { "S&uper Tagging...", 0x7f04, 0, NULL, 0 },
    { "&Find Track(s) in Music Library...\tCtrl+F", 32928, 0, NULL, 0 },
    { "Sea&rch and Add Track(s) from All Drives...", 33246, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Preview Track", 32887, 0, NULL, 0 },
    { "Add Track(s) to Pla&ylist", 32888, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Music &Library Settings...", 32889, 0, NULL, 0 },
};
static const mm_menu_def menu_105_3_0[] = {
    { "&Start", 32817, 0, NULL, 0 },
    { "S&top", 32819, 0, NULL, 0 },
    { "&Cancel", 32820, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "C&DDB Refresh", 32821, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Select &All", 32822, 0, NULL, 0 },
    { "Select &None", 32823, 0, NULL, 0 },
};
static const mm_menu_def menu_105_3_1[] = {
    { "&Line In", 32851, 0, NULL, 0 },
    { "&Mic In", 32951, 0, NULL, 0 },
    { "&System Mixer", 32952, 0, NULL, 0 },
};
static const mm_menu_def menu_105_3_2[] = {
    { "&MP3 (160 kbps)", 32825, 0, NULL, 0 },
    { "M&P3 (128 kbps)", 32827, 0, NULL, 0 },
    { "&Windows Media (128 kbps)", 32826, 0, NULL, 0 },
    { "WAV &Format", 32828, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "MP&3 (96 kbps)", 32830, 0, NULL, 0 },
    { "Windows Medi&a (96 kbps)", 32829, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "MP3 (&64 kbps)", 32832, 0, NULL, 0 },
    { "Windows Media (6&4 kbps)", 32831, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Custom &VBR", 32833, 0, NULL, 0 },
    { "Cu&stom CBR", 32834, 0, NULL, 0 },
    { "&Custom Windows Media", 32835, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Ogg Vorbis", 34110, 0, NULL, 0 },
    { "&FLAC", 34111, 0, NULL, 0 },
    { "O&pus", 34112, 0, NULL, 0 },
};
static const mm_menu_def menu_105_3[] = {
    { "&Control", 0, 0, menu_105_3_0, sizeof menu_105_3_0 / sizeof menu_105_3_0[0] },
    { "&Source", 0, 0, menu_105_3_1, sizeof menu_105_3_1 / sizeof menu_105_3_1[0] },
    { "&Quality", 0, 0, menu_105_3_2, sizeof menu_105_3_2 / sizeof menu_105_3_2[0] },
    { "Send &Album info to CDDB...", 32953, 0, NULL, 0 },
    { "Se&ttings...", 32816, 0, NULL, 0 },
};
static const mm_menu_def menu_105_14[] = {
    { "&My Library", 32788, 0, NULL, 0 },
    { "MusicMatch Radi&o", 33236, 0, NULL, 0 },
    { "Music &Guide", 33268, 0, NULL, 0 },
    { "&Now Playing", 32787, 0, NULL, 0 },
    { "&Recorder", 32789, 0, NULL, 0 },
    { "Media &Window", 32918, 0, NULL, 0 },
};
static const mm_menu_def menu_105[] = {
    { "&Player", 0, 0, menu_105_0, sizeof menu_105_0 / sizeof menu_105_0[0] },
    { "Play&list", 0, 0, menu_105_1, sizeof menu_105_1 / sizeof menu_105_1[0] },
    { "&Music Library", 0, 0, menu_105_2, sizeof menu_105_2 / sizeof menu_105_2[0] },
    { "&Recorder", 0, 0, menu_105_3, sizeof menu_105_3 / sizeof menu_105_3[0] },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Add New Features", 33228, 0, NULL, 0 },
    { "&Get Music Recommendations", 33256, 0, NULL, 0 },
    { "&Update Software", 32806, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Change Skin...", 32800, 0, NULL, 0 },
    { "&Download Skins", 32930, 0, NULL, 0 },
    { "Change Text &Size...", 32913, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Settings\tCtrl+Shift+S", 32803, 0, NULL, 0 },
    { "Sh&ow", 0, 0, menu_105_14, sizeof menu_105_14 / sizeof menu_105_14[0] },
    { "&Full Player View\tAlt+page up", 32791, 0, NULL, 0 },
};
static const mm_menu_def menu_109_0[] = {
    { "By &Internet", 32813, 0, NULL, 0 },
    { "By &Mail", 32814, 0, NULL, 0 },
    { "By &Phone", 32815, 0, NULL, 0 },
};
static const mm_menu_def menu_109[] = {
    { "&Purchase Upgrade", 0, 0, menu_109_0, sizeof menu_109_0 / sizeof menu_109_0[0] },
    { "&Get Key...", 32804, 0, NULL, 0 },
    { "&Enter Key...", 32805, 0, NULL, 0 },
    { "&Update Software...", 32806, 0, NULL, 0 },
    { "&User Registration Info...", 33233, 0, NULL, 0 },
};
static const mm_menu_def menu_121_3[] = {
    { "&MusicMatch Home", 32810, 0, NULL, 0 },
    { "&Frequently Asked Questions", 32811, 0, NULL, 0 },
    { "&CDDB - The #1 CD Info Source", 33267, 0, NULL, 0 },
};
static const mm_menu_def menu_121_5[] = {
    { "By &Internet", 32813, 0, NULL, 0 },
    { "By &Mail", 32814, 0, NULL, 0 },
    { "By &Phone", 32815, 0, NULL, 0 },
};
static const mm_menu_def menu_121_6[] = {
    { "&User Registration Info...", 33233, 0, NULL, 0 },
    { "&Retrieve Lost Key...", 32804, 0, NULL, 0 },
    { "&Enter Key...", 32805, 0, NULL, 0 },
};
static const mm_menu_def menu_121[] = {
    { "&MusicFire Matchbox Help", 32807, 0, NULL, 0 },
    { "Getting &Started", 32808, 0, NULL, 0 },
    { "&Tip of the Day", 33260, 0, NULL, 0 },
    { "Additional Help &Online", 0, 0, menu_121_3, sizeof menu_121_3 / sizeof menu_121_3[0] },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Purchase Upgrade", 0, 0, menu_121_5, sizeof menu_121_5 / sizeof menu_121_5[0] },
    { "Re&gistration", 0, 0, menu_121_6, sizeof menu_121_6 / sizeof menu_121_6[0] },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Request Technical Support...", 32876, 0, NULL, 0 },
    { "Online Satisfaction Survey", 32906, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Support Music&Brainz...", 0x7f03, 0, NULL, 0 },
    { "&About MusicFire Matchbox", 32812, 0, NULL, 0 },
};
static const mm_menu_def menu_144[] = {
    { "Sort", 33212, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Album", 32891, 0, NULL, 0 },
    { "Artist", 32890, 0, NULL, 0 },
    { "Artist URL", 33222, 0, NULL, 0 },
    { "Audio file URL", 33223, 0, NULL, 0 },
    { "Bitrate", 33224, 0, NULL, 0 },
    { "Buy CD URL", 33221, 0, NULL, 0 },
    { "Genre", 33214, 0, NULL, 0 },
    { "Mode", 32895, 0, NULL, 0 },
    { "Mood", 33215, 0, NULL, 0 },
    { "Preference", 33216, 0, NULL, 0 },
    { "Situation", 33217, 0, NULL, 0 },
    { "File Name", 32893, 0, NULL, 0 },
    { "Track Title", 32892, 0, NULL, 0 },
    { "Tempo", 33218, 0, NULL, 0 },
    { "Time", 33219, 0, NULL, 0 },
    { "Track #", 32894, 0, NULL, 0 },
    { "Year", 33220, 0, NULL, 0 },
};
static const mm_menu_def menu_157[] = {
    { "&Add Track(s) to Playlist", 32888, 0, NULL, 0 },
    { "&Edit Track Tag(s)...", 32886, 0, NULL, 0 },
    { "S&uper Tagging...", 0x7f04, 0, NULL, 0 },
    { "&Preview Track", 33239, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Remove Track Tag...", 32922, 0, NULL, 0 },
    { "&Delete Track(s)", 33238, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&View Art Library", 32924, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Select All", 32919, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Pri&nt Music Library...", 33240, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Library Properties...", 33201, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Set default purchase setting...", 32962, 0, NULL, 0 },
    { "Clear default purchase setting", 32963, 0, NULL, 0 },
};
static const mm_menu_def menu_160[] = {
    { "&MusicMatch Home Page", 32908, 0, NULL, 0 },
    { "&CDDB Home Page", 32909, 0, NULL, 0 },
    { "&Buy CD Site", 32910, 0, NULL, 0 },
    { "&Internet Music Site", 32911, 0, NULL, 0 },
    { "M&usic Search", 32915, 0, NULL, 0 },
    { "MusicMatch &Frequently Asked Questions", 32912, 0, NULL, 0 },
};
static const mm_menu_def menu_174[] = {
    { "Send Song(s) To Playlist", 32925, 0, NULL, 0 },
    { "Send Album To Playlist", 32926, 0, NULL, 0 },
    { "Reset", 32927, 0, NULL, 0 },
    { "Close Window", 2, 0, NULL, 0 },
};
static const mm_menu_def menu_200[] = {
    { "&Set default purchase setting...", 32961, 0, NULL, 0 },
    { "&Clear default purchase setting", 32960, 0, NULL, 0 },
};
static const mm_menu_def menu_201[] = {
    { "Sort", 33212, 0, NULL, 0 },
    { "Expand All", 33225, 0, NULL, 0 },
    { "Collapse All", 33226, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "All Tracks", 33209, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "View by Albums", 33202, 0, NULL, 0 },
    { "View by Artists", 33203, 0, NULL, 0 },
    { "View by Genres", 33205, 0, NULL, 0 },
    { "View by Moods", 33204, 0, NULL, 0 },
    { "View by Preferences", 33207, 0, NULL, 0 },
    { "View by Tempos", 33206, 0, NULL, 0 },
    { "View by Year", 33208, 0, NULL, 0 },
};
static const mm_menu_def menu_212[] = {
    { "Play Track", 33262, 0, NULL, 0 },
    { "Edit Track &Tag(s)...", 33245, 0, NULL, 0 },
    { "&Remove from Playlist", 33241, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Create CD from Playlist...", 33202, 0, NULL, 0 },
    { "&Export Playlist Tracks...", 32877, 0, NULL, 0 },
    { "&Print Playlist(s)...", 33242, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Purchase Selected Track(s)...", 33248, 0, NULL, 0 },
};
static const mm_menu_def menu_299_8[] = {
    { "Send Playlist to &Rio...", 32873, 0, NULL, 0 },
    { "&Device Settings", 32875, 0, NULL, 0 },
    { "Send Playlist to &NOMAD...", 32874, 0, NULL, 0 },
};
static const mm_menu_def menu_299[] = {
    { "&Open...\tCtrl+O", 32797, 0, NULL, 0 },
    { "&Convert...", 32798, 0, NULL, 0 },
    { "&Add New Track(s) to Music Library...", 32884, 0, NULL, 0 },
    { "Open Music &Library...", 33254, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Print...", 33232, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Export Playlist Tracks...", 32877, 0, NULL, 0 },
    { "Send to &Device", 0, 0, menu_299_8, sizeof menu_299_8 / sizeof menu_299_8[0] },
    { "C&reate CD from Playlist...", 33211, 0, NULL, 0 },
    { "M&iniDisc Analog Trackmarking", 33247, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "E&xit", 32799, 0, NULL, 0 },
};
static const mm_menu_def menu_300[] = {
    { "Playlist Track &Tag(s)...", 33258, 0, NULL, 0 },
    { "Select &All in Playlist", 33259, 0, NULL, 0 },
    { "Clea&r Playlist", 32904, 0, NULL, 0 },
    { "&Copy Art to Clipboard", 32917, 0, NULL, 0 },
    { "&Paste/Tag Art from Clipboard         Ctrl+V", 32916, 0, NULL, 0 },
};
static const mm_menu_def menu_301_12[] = {
    { "Select &Visualization...\tCtrl+Shift+I", 33229, 0, NULL, 0 },
    { "&Start/Stop Visualization\tCtrl+I", 33243, 0, NULL, 0 },
    { "&Configure Visualization...", 33244, 0, NULL, 0 },
};
static const mm_menu_def menu_301_13[] = {
    { "&Select...", 33253, 0, NULL, 0 },
    { "&Enable", 33251, 0, NULL, 0 },
    { "&Show UI", 33250, 0, NULL, 0 },
};
static const mm_menu_def menu_301[] = {
    { "&Small Player View\tAlt+page down", 32792, 0, NULL, 0 },
    { "&Full Player View\tAlt+page up", 32791, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&My Library", 32788, 0, NULL, 0 },
    { "MusicMatch Radi&o", 33236, 0, NULL, 0 },
    { "Music &Guide", 33268, 0, NULL, 0 },
    { "&Now Playing", 32787, 0, NULL, 0 },
    { "&Recorder", 32789, 0, NULL, 0 },
    { "Media &Window", 32918, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Buy CD Site", 32910, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Visualizations", 0, 0, menu_301_12, sizeof menu_301_12 / sizeof menu_301_12[0] },
    { "Sound En&hancement", 0, 0, menu_301_13, sizeof menu_301_13 / sizeof menu_301_13[0] },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Auto Arrange Com&ponents", 32801, 0, NULL, 0 },
    { "&Always on Top\tCtrl+T", 32796, 0, NULL, 0 },
};
static const mm_menu_def menu_302_0[] = {
    { "&Open...\tCtrl+O", 32797, 0, NULL, 0 },
    { "Open Music &Library...", 33254, 0, NULL, 0 },
    { "&Convert...", 32798, 0, NULL, 0 },
    { "&Add New Track to Music Library...", 32884, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "E&xit", 32799, 0, NULL, 0 },
};
static const mm_menu_def menu_302_2[] = {
    { "&Paste/Tag art from clipboard\tCtrl+V", 32916, 0, NULL, 0 },
    { "&Copy art to clipboard", 32917, 0, NULL, 0 },
};
static const mm_menu_def menu_302_5_12[] = {
    { "Select &Visualization...\tCtrl+Shift+I", 33229, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Start/Stop Visualization\tCtrl+I", 33243, 0, NULL, 0 },
    { "&Configure Visualization...", 33244, 0, NULL, 0 },
};
static const mm_menu_def menu_302_5[] = {
    { "&Small View\tAlt+page down", 32792, 0, NULL, 0 },
    { "&Full View\tAlt+page up", 32791, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Show &Track Info", 32787, 0, NULL, 0 },
    { "Show &Music Library", 32788, 0, NULL, 0 },
    { "Show &Recorder", 32789, 0, NULL, 0 },
    { "Show Media &Window", 32918, 0, NULL, 0 },
    { "Show &Browser", 32920, 0, NULL, 0 },
    { "Show MusicMatch &Guide", 32929, 0, NULL, 0 },
    { "Show MusicMatch Radi&o", 33236, 0, NULL, 0 },
    { "Show Art &Library", 32923, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Visualizations", 0, 0, menu_302_5_12, sizeof menu_302_5_12 / sizeof menu_302_5_12[0] },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Change Skin...", 32800, 0, NULL, 0 },
    { "&Download Skins...", 32930, 0, NULL, 0 },
    { "Change Te&xt Size...", 32913, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "&Always on Top\tCtrl+T", 32796, 0, NULL, 0 },
    { NULL, 0, MM_MD_SEPARATOR, NULL, 0 },
    { "Auto Arrange Com&ponents", 32801, 0, NULL, 0 },
};
static const mm_menu_def menu_302_10[] = {
    { "Music Guide", 32911, 0, NULL, 0 },
    { "Recommendations", 33256, 0, NULL, 0 },
    { "M&usic Search", 32915, 0, NULL, 0 },
    { "&Buy CD Site", 32910, 0, NULL, 0 },
};
static const mm_menu_def menu_302[] = {
    { "&File", 0, 0, menu_302_0, sizeof menu_302_0 / sizeof menu_302_0[0] },
    { "&Create CD from Playlist...", 33211, 0, NULL, 0 },
    { "&Edit", 0, 0, menu_302_2, sizeof menu_302_2 / sizeof menu_302_2[0] },
    { "M&iniDisc Analog Trackmarking", 33247, 0, NULL, 0 },
    { "Show Art &Library", 32923, 0, NULL, 0 },
    { "&View", 0, 0, menu_302_5, sizeof menu_302_5 / sizeof menu_302_5[0] },
    { "Pri&nt...", 33232, 0, NULL, 0 },
    { "&Change Skin...", 32800, 0, NULL, 0 },
    { "&Download Skins...", 32930, 0, NULL, 0 },
    { "Change Te&xt Size...", 32913, 0, NULL, 0 },
    { "Online Music", 0, 0, menu_302_10, sizeof menu_302_10 / sizeof menu_302_10[0] },
};
static const mm_menu_def menu_310_0[] = {
    { "&Open", 32797, 0, NULL, 0 },
};
static const mm_menu_def menu_310_1[] = {
    { "Paste/Tag Art From Clipboard      (Ctrl-v)", 32916, 0, NULL, 0 },
    { "&Copy Art to Clipboard", 32917, 0, NULL, 0 },
};
static const mm_menu_def menu_310_2[] = {
    { "<place holder>", 33266, 0, NULL, 0 },
};
static const mm_menu_def menu_310_3[] = {
    { "&Select", 33229, 0, NULL, 0 },
    { "S&tart/Stop", 33243, 0, NULL, 0 },
    { "Configure", 33244, 0, NULL, 0 },
};
static const mm_menu_def menu_310_4[] = {
    { "&Select...", 33253, 0, NULL, 0 },
    { "&Enable", 33251, 0, NULL, 0 },
    { "&Show UI", 33250, 0, NULL, 0 },
};
static const mm_menu_def menu_310[] = {
    { "&File", 0, 0, menu_310_0, sizeof menu_310_0 / sizeof menu_310_0[0] },
    { "&Edit", 0, 0, menu_310_1, sizeof menu_310_1 / sizeof menu_310_1[0] },
    { "&Skins", 0, 0, menu_310_2, sizeof menu_310_2 / sizeof menu_310_2[0] },
    { "&Visualizations", 0, 0, menu_310_3, sizeof menu_310_3 / sizeof menu_310_3[0] },
    { "Sound En&hancement", 0, 0, menu_310_4, sizeof menu_310_4 / sizeof menu_310_4[0] },
};
static const mm_menu_def menu_drives[] = {
    { "", MM_MENU_DRIVE_FIRST, 0, NULL, 0 },
};
const mm_menu_res mm_menu_resources[] = {
    { 105, menu_105, sizeof menu_105 / sizeof menu_105[0] },
    { 109, menu_109, sizeof menu_109 / sizeof menu_109[0] },
    { 121, menu_121, sizeof menu_121 / sizeof menu_121[0] },
    { 144, menu_144, sizeof menu_144 / sizeof menu_144[0] },
    { 157, menu_157, sizeof menu_157 / sizeof menu_157[0] },
    { 160, menu_160, sizeof menu_160 / sizeof menu_160[0] },
    { 174, menu_174, sizeof menu_174 / sizeof menu_174[0] },
    { 200, menu_200, sizeof menu_200 / sizeof menu_200[0] },
    { 201, menu_201, sizeof menu_201 / sizeof menu_201[0] },
    { 212, menu_212, sizeof menu_212 / sizeof menu_212[0] },
    { 299, menu_299, sizeof menu_299 / sizeof menu_299[0] },
    { 300, menu_300, sizeof menu_300 / sizeof menu_300[0] },
    { 301, menu_301, sizeof menu_301 / sizeof menu_301[0] },
    { 302, menu_302, sizeof menu_302 / sizeof menu_302[0] },
    { 310, menu_310, sizeof menu_310 / sizeof menu_310[0] },
    { MM_MENU_DRIVES, menu_drives, sizeof menu_drives / sizeof menu_drives[0] },
    { 0, NULL, 0 }
};
