#!/bin/sh
set -eu
DEST=$1 EXE=$2; shift 2
SKINS= HP= EXTRA=
while [ $# -gt 0 ]; do
    case $1 in --skins) SKINS=$2 ;; --hp) HP=$2 ;; --extra) EXTRA="$EXTRA $2" ;; *) echo "unknown option $1" >&2; exit 2 ;; esac
    shift 2
done
TOOLS=$(cd "$(dirname "$0")" && pwd)
RES=$TOOLS/../res
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
rm -rf "$DEST"
mkdir -p "$DEST/Skins" "$DEST/Resources" "$DEST/icons" "$DEST/HTML_HELP" "$DEST/NetMusic" "$DEST/Images" \
         "$DEST/JewelCase" "$DEST/Plugins/Visual_WA"
cp -R "$RES/." "$DEST/"
7z x -y -o"$TMP/sfx" "$EXE" >/dev/null
for g in MmjbMainGroup HTML_HELP Help NetMusic Images JewelCase Database TrackList Visualizations; do
    mkdir -p "$TMP/g/$g"
    (cd "$TMP/g/$g" && unshield -g "$g" -d . x "$TMP/sfx/data1.cab" >/dev/null)
done
find1() { find "$TMP/g/$1" -type f -iname "$2" | head -1; }
MMJB=$(find1 MmjbMainGroup mmjb.exe)
TRAY=$(find1 MmjbMainGroup mm_tray.exe)
[ -n "$MMJB" ] && [ -n "$TRAY" ] || { echo "mmjb.exe / mm_tray.exe not found in $EXE" >&2; exit 1; }
for z in "$TMP"/sfx/Skins/*.mmz ${SKINS:+"$SKINS"} ${HP:+"$HP"}; do
    [ -f "$z" ] && unzip -o -q "$z" -d "$DEST/Skins"
done
for x in $EXTRA; do
    z=${x%%=*} name=${x#*=}
    rm -rf "$TMP/x" && mkdir "$TMP/x" && unzip -q "$z" -d "$TMP/x"
    set -- "$TMP"/x/*/
    [ $# -eq 1 ] && [ -f "$1/mmtheme.ini" ] || { echo "$z: not one skin folder with mmtheme.ini" >&2; exit 1; }
    [ ! -e "$DEST/Skins/$name" ] || { echo "$z: skin folder $name exists" >&2; exit 1; }
    mv "$1" "$DEST/Skins/$name"
done
cp "$TMP/sfx/MMSetup.ini" "$DEST/"
cp "$(find1 MmjbMainGroup splash.bmp)" "$(find1 MmjbMainGroup mmjbstart.wav)" "$DEST/"
cp "$(find1 Database DbParams.ini)" "$(find1 TrackList TrackListConfig.ini)" "$DEST/"
cp "$(find1 JewelCase JewelCaseConfig.ini)" "$DEST/JewelCase/"
cp "$(find1 Visualizations MMVisual.int)" "$DEST/Plugins/Visual_WA/"
for f in FrontCover InsideCover BackCover CdLabel logo_l logo_r; do cp "$(find1 Images "$f.bmp")" "$DEST/Images/"; done
find "$TMP/g/NetMusic" -type f -exec cp {} "$DEST/NetMusic/" \;
for f in "3D_LOGO's_linear_jukebox.gif" 3D_LOGO_linear.gif Add_Music_Files.htm "Create_MP3,_WAV_and_WMA_files.htm" \
         Create_Music_CDs.htm Getting_Started.htm MusicMatch_Guide.htm MusicMatch_Radio.htm Play_Music_CDs.htm \
         Playing_Music_Files.htm Playing_Music_Files_Menu.htm Purchase.htm Radio1.gif Radio_RB2.gif buttonCDR.gif \
         buttonCDTab.gif buttonGOGuide.gif buttonLeftArrow.gif buttonMyLibrary.gif buttonRadioTab.gif buttonRec.gif \
         getting_started_wordsb.gif gettingstarted_RB_8.gif gettunes2.gif microphone1.gif mm_j_b2_3Dc.gif recs.gif \
         rip3.gif sound.gif tips.txt upgrade2.gif; do
    cp "$(find1 HTML_HELP "$f")" "$DEST/HTML_HELP/"
done
CHM=$(find1 Help mmjb.chm)
[ -n "$CHM" ] || { echo "mmjb.chm not found in $EXE" >&2; exit 1; }
7z x -y -o"$DEST/Help" "$CHM" >/dev/null
python3 - "$DEST/Help" <<'PY'
import html, os, re, shutil, struct, sys
d = sys.argv[1]
b = open(os.path.join(d, '#SYSTEM'), 'rb').read()
p, top, title = 4, 'About_MusicMatch_Jukebox.htm', 'MusicMatch Jukebox - 6.0'
while p + 4 <= len(b):
    c, l = struct.unpack('<HH', b[p:p + 4]); v = b[p + 4:p + 4 + l].split(b'\0')[0].decode('latin-1'); p += 4 + l
    if c == 2: top = v
    if c == 3: title = v
out = []
for tok in re.findall(r'<ul>|</ul>|<object type="text/sitemap">.*?</object>', open(os.path.join(d, 'MMJB.hhc'), encoding='latin-1').read(), re.S | re.I):
    if tok.lower() == '<ul>': out.append('<ul>'); continue
    if tok.lower() == '</ul>': out.append('</ul>'); continue
    name = re.search(r'name="Name" value="([^"]*)"', tok, re.I); loc = re.search(r'name="Local" value="([^"]*)"', tok, re.I)
    n = html.escape(html.unescape(name.group(1)).strip()) if name else ''
    out.append('<li><a href="%s" target="topic">%s</a>' % (html.escape(loc.group(1)), n) if loc else '<li><b>%s</b>' % n)
for f in os.listdir(d):
    if f[0] in '#$':
        q = os.path.join(d, f); shutil.rmtree(q) if os.path.isdir(q) else os.remove(q)
open(os.path.join(d, 'index.html'), 'w', encoding='latin-1').write(
    '<!DOCTYPE html><html><head><meta charset="windows-1252"><title>%s</title><style>body{margin:0;display:flex;height:100vh;font:13px sans-serif}'
    'nav{width:280px;overflow:auto;border-right:1px solid #999;padding:4px}nav ul{padding-left:16px;margin:0}'
    'iframe{flex:1;border:0}</style></head><body><nav>%s</nav><iframe name="topic" src="%s"></iframe></body></html>\n'
    % (html.escape(title), '\n'.join(out), html.escape(top)))
PY
for id in 141 142 155 184 186 192 204 222 245 246 247 248 249 250 251 252 253 254 255 256 257 258 \
          278 281 282 283 308 309 316 317 318 326 1023 1024 1025; do
    wrestool -x --type=2 --name=$id "$MMJB" > "$DEST/Resources/mmjb_$id.bmp"
done
for id in 229 230 313 314 315; do
    wrestool -x --type=14 --name=$id "$MMJB" > "$DEST/Resources/mmjb_$id.ico"
done
wrestool -x --type=14 --name=151 "$MMJB" > "$TMP/app.ico"
wrestool -x --type=14 --name=138 "$TRAY" > "$TMP/t138.ico"
wrestool -x --type=14 --name=130 "$TRAY" > "$TMP/t130.ico"
icotool -x -i 4 -o "$DEST/icons/mfmb-16.png" "$TMP/app.ico"
icotool -x -i 8 -o "$DEST/icons/mfmb-32.png" "$TMP/app.ico"
icotool -x -i 12 -o "$DEST/icons/mfmb-48.png" "$TMP/app.ico"
icotool -x -i 1 -o "$DEST/icons/mfmb_tray-16.png" "$TMP/t138.ico"
icotool -x -i 8 -o "$TMP/t32.png" "$TMP/t130.ico"
icotool -x -i 12 -o "$TMP/t48.png" "$TMP/t130.ico"
python3 "$TOOLS/tray_icon.py" "$DEST/Resources/mm_tray_138.argb" "$DEST/icons/mfmb_tray-16.png" "$TMP/t32.png" "$TMP/t48.png"
python3 "$TOOLS/dialogs.py" "$MMJB" "$DEST/Dialogs.txt" >/dev/null
python3 "$TOOLS/dialogs.py" --tray "$TRAY" "$DEST/Dialogs-tray.txt" >/dev/null
MMDB=$(find1 Database mmdb.dll)
[ -n "$MMDB" ] && python3 "$TOOLS/dialogs.py" --base 0x10000 "$MMDB" "$DEST/Dialogs-mmdb.txt" >/dev/null
echo "data/ built: $(ls "$DEST/Skins" | wc -l) skins"
