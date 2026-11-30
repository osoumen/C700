// c700state: C700 の保存データ（AU ClassInfo / .aupreset, VST2 fxb/fxp チャンク）を
// 比較用の正規化テキストに書き出すツール。
//
//   c700state dump <file>                                  ファイルをそのままデコードして出力
//   c700state au-roundtrip  <C700.component> <in> <out>    AU に読み込ませ、保存し直した ClassInfo を書き出す
//   c700state vst-roundtrip <C700.vst>       <in> <out>    VST2 に読み込ませ、保存し直した fxb/fxp を書き出す
//
// round-trip はビルド済みプラグインを実際にロードして状態を復元させるため、
// 旧バージョン互換のための補正（SustainMode/SR2 など）も反映された結果になる。
// プロパティの型や保存キーは C700Properties.cpp の表をそのまま使う。

#include <CoreFoundation/CoreFoundation.h>
#include <AudioToolbox/AudioToolbox.h>
#include <CommonCrypto/CommonDigest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "C700Properties.h"
#include "C700Parameters.h"
#include "pluginterfaces/vst2.x/aeffectx.h"

// ---------------------------------------------------------------------------
// 共通

typedef std::vector<unsigned char> Bytes;

static std::map<int, PropertyDescription> gProps;

static void die(const char *fmt, const char *arg = "")
{
    fprintf(stderr, "c700state: ");
    fprintf(stderr, fmt, arg);
    fprintf(stderr, "\n");
    exit(1);
}

static bool readFile(const char *path, Bytes &out)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) out.insert(out.end(), buf, buf + n);
    fclose(fp);
    return true;
}

static bool writeFile(const char *path, const void *data, size_t size)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    bool ok = fwrite(data, 1, size, fp) == size;
    fclose(fp);
    return ok;
}

static uint32_t be32(const unsigned char *p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }
static void putBe32(Bytes &b, uint32_t v) { b.push_back(v >> 24); b.push_back(v >> 16); b.push_back(v >> 8); b.push_back(v); }
static int32_t le32(const unsigned char *p) { int32_t v; memcpy(&v, p, 4); return v; }   // C700 のチャンクはホストのエンディアン（x86/arm とも LE）

static std::string fourcc(uint32_t v)
{
    char s[5] = { char(v >> 24), char(v >> 16), char(v >> 8), char(v), 0 };
    return s;
}

static std::string fmtF(float v)  { char s[64]; snprintf(s, sizeof(s), "%.9g", v);  return s; }
static std::string fmtD(double v) { char s[64]; snprintf(s, sizeof(s), "%.17g", v); return s; }
static std::string fmtI(long v)   { char s[64]; snprintf(s, sizeof(s), "%ld", v);   return s; }

static std::string quote(const std::string &str)
{
    std::string r = "\"";
    for (unsigned char c : str) {
        if (c == '"' || c == '\\') { r += '\\'; r += char(c); }
        else if (c < 0x20 || c == 0x7f) { char s[8]; snprintf(s, sizeof(s), "\\x%02x", c); r += s; }
        else r += char(c);
    }
    return r + "\"";
}

static std::string fmtData(const unsigned char *p, size_t n)
{
    unsigned char md[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(p, (CC_LONG)n, md);
    std::string r = "len=" + fmtI((long)n) + " sha256=";
    for (unsigned char c : md) { char s[3]; snprintf(s, sizeof(s), "%02x", c); r += s; }
    return r;
}

static std::string cfToStd(CFStringRef s)
{
    if (!s) return "";
    CFIndex len = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
    std::vector<char> buf(len);
    if (!CFStringGetCString(s, buf.data(), len, kCFStringEncodingUTF8)) return "";
    return buf.data();
}

static std::string cfTypeName(CFTypeRef v)
{
    CFStringRef d = CFCopyTypeIDDescription(CFGetTypeID(v));
    std::string r = cfToStd(d);
    CFRelease(d);
    return r;
}

static const PropertyDescription *findProp(int propId)
{
    auto it = gProps.find(propId);
    return it == gProps.end() ? NULL : &it->second;
}

static const PropertyDescription *findPropByKey(const std::string &key, bool prog)
{
    for (auto &kv : gProps) {
        const PropertyDescription &d = kv.second;
        if (key == d.savekey && (prog ? d.saveToProg : d.saveToSong)) return &d;
    }
    return NULL;
}

// ---------------------------------------------------------------------------
// 正規化された状態

struct State {
    std::vector<std::string> comments;                    // 比較対象外（ヘッダ情報など）
    std::map<int, std::string> params;                    // パラメータ番号 -> 実値
    std::map<std::string, std::string> song;              // saveToSong プロパティ（保存キー）
    std::map<int, std::map<std::string, std::string> > progs;   // 音色番号 -> saveToProg プロパティ
    std::vector<std::string> notes;                       // 不明なキーやチャンクなど（比較対象）
};

static void printState(State st, FILE *fp)
{
    // CFDictionary の列挙順は不定なので、出力は常に並べ替える
    std::sort(st.comments.begin(), st.comments.end());
    std::sort(st.notes.begin(), st.notes.end());
    for (auto &c : st.comments) fprintf(fp, "# %s\n", c.c_str());
    for (auto &p : st.params) {
        const char *name = p.first < kNumberOfParameters ? C700Parameters::GetParameterName(p.first) : "?";
        fprintf(fp, "param.%02d = %s    ; %s\n", p.first, p.second.c_str(), name);
    }
    for (auto &s : st.song) fprintf(fp, "song.%s = %s\n", s.first.c_str(), s.second.c_str());
    for (auto &pg : st.progs)
        for (auto &kv : pg.second) fprintf(fp, "pg%03d.%s = %s\n", pg.first, kv.first.c_str(), kv.second.c_str());
    for (auto &n : st.notes) fprintf(fp, "note: %s\n", n.c_str());
}

// ---------------------------------------------------------------------------
// AU (ClassInfo / .aupreset)

static std::string fmtCFValue(CFTypeRef v, const PropertyDescription &d)
{
    CFTypeID t = CFGetTypeID(v);
    switch (d.dataType) {
        case propertyDataTypeFloat32:
            if (t == CFNumberGetTypeID()) { float f; CFNumberGetValue((CFNumberRef)v, kCFNumberFloatType, &f); return fmtF(f); }
            break;
        case propertyDataTypeDouble:
            if (t == CFNumberGetTypeID()) { double f; CFNumberGetValue((CFNumberRef)v, kCFNumberDoubleType, &f); return fmtD(f); }
            break;
        case propertyDataTypeInt32:
            if (t == CFNumberGetTypeID()) { int i; CFNumberGetValue((CFNumberRef)v, kCFNumberIntType, &i); return fmtI(i); }
            break;
        case propertyDataTypeBool:
            if (t == CFBooleanGetTypeID()) return CFBooleanGetValue((CFBooleanRef)v) ? "1" : "0";
            break;
        case propertyDataTypeString:
            if (t == CFStringGetTypeID()) return quote(cfToStd((CFStringRef)v));
            break;
        case propertyDataTypeFilePath:
            if (t == CFDataGetTypeID()) {
                CFDataRef data = (CFDataRef)v;
                CFURLRef url = CFURLCreateWithBytes(NULL, CFDataGetBytePtr(data), CFDataGetLength(data), kCFStringEncodingUTF8, NULL);
                if (!url) return "!badurl";
                CFStringRef path = CFURLCopyFileSystemPath(url, kCFURLPOSIXPathStyle);
                std::string r = quote(cfToStd(path));
                CFRelease(path);
                CFRelease(url);
                return r;
            }
            break;
        case propertyDataTypeVariableData:
            if (t == CFDataGetTypeID()) return fmtData(CFDataGetBytePtr((CFDataRef)v), CFDataGetLength((CFDataRef)v));
            break;
        default:
            break;
    }
    return "!type:" + cfTypeName(v);
}

struct FxFile {
    bool isPreset = false;
    bool realParams = false;   // 新しい形式（iPlug2 版）はパラメータを実際の値で持つ
    const unsigned char *chunk = NULL;
    size_t chunkSize = 0;
};

// iPlug2 版の新しい保存形式: int 'C7ST', int version, int size, 続けて size バイトの状態チャンク
// （iplug/C700State.cpp）。VST2 ではこの前に iPlug2 のヘッダやプリセットの枠が付くので、位置は探して見つける。
static const int32_t kNewStateMagic = 'C7ST';

static bool findNewState(const unsigned char *p, size_t len, FxFile &fx, State &st)
{
    for (size_t pos = 0; pos + 12 <= len; pos++) {
        if (le32(p + pos) != kNewStateMagic) continue;
        int32_t ver = le32(p + pos + 4), size = le32(p + pos + 8);
        if (size < 0 || pos + 12 + size > len) continue;
        st.comments.push_back("c700.state version = " + fmtI(ver) + " offset = " + fmtI((long)pos));
        fx.chunk = p + pos + 12;
        fx.chunkSize = size;
        fx.isPreset = false;
        fx.realParams = true;
        return true;
    }
    return false;
}

static void decodeVSTChunk(FxFile fx, State &st);

static void decodeAUParams(CFDataRef data, State &st)
{
    const unsigned char *p = CFDataGetBytePtr(data);
    size_t len = CFDataGetLength(data), pos = 0;
    // AUBase::SaveState の形式: [scope][element][数] ([id][float]...) の繰り返し。すべてビッグエンディアン
    while (pos + 12 <= len) {
        uint32_t scope = be32(p + pos), elem = be32(p + pos + 4), n = be32(p + pos + 8);
        pos += 12;
        for (uint32_t i = 0; i < n; i++) {
            if (pos + 8 > len) { st.notes.push_back("au.data truncated"); return; }
            uint32_t id = be32(p + pos), bits = be32(p + pos + 4);
            float f; memcpy(&f, &bits, 4);
            pos += 8;
            if (scope == kAudioUnitScope_Global && elem == 0) st.params[id] = fmtF(f);
            else st.notes.push_back("au.param scope=" + fmtI(scope) + " elem=" + fmtI(elem) + " id=" + fmtI(id) + " = " + fmtF(f));
        }
    }
    if (pos != len) st.notes.push_back("au.data trailing bytes=" + fmtI(long(len - pos)));
}

static void decodeAUProg(int pgnum, CFDictionaryRef dict, State &st)
{
    std::map<std::string, std::string> &pg = st.progs[pgnum];
    CFIndex n = CFDictionaryGetCount(dict);
    std::vector<const void *> keys(n), vals(n);
    CFDictionaryGetKeysAndValues(dict, keys.data(), vals.data());
    for (CFIndex i = 0; i < n; i++) {
        std::string k = cfToStd((CFStringRef)keys[i]);
        const PropertyDescription *d = findPropByKey(k, true);
        if (d) pg[k] = fmtCFValue(vals[i], *d);
        else st.notes.push_back("pg" + fmtI(pgnum) + " unknown key " + quote(k) + " (" + cfTypeName(vals[i]) + ")");
    }
}

static void decodeAU(CFDictionaryRef dict, State &st)
{
    CFIndex n = CFDictionaryGetCount(dict);
    std::vector<const void *> keys(n), vals(n);
    CFDictionaryGetKeysAndValues(dict, keys.data(), vals.data());
    for (CFIndex i = 0; i < n; i++) {
        if (CFGetTypeID(keys[i]) != CFStringGetTypeID()) continue;
        std::string k = cfToStd((CFStringRef)keys[i]);
        CFTypeRef v = vals[i];
        int pgnum;
        char tail;
        if (k == "data" && CFGetTypeID(v) == CFDataGetTypeID()) {
            const unsigned char *dp = CFDataGetBytePtr((CFDataRef)v);
            size_t dlen = CFDataGetLength((CFDataRef)v);
            FxFile fx;
            if (dlen >= 4 && le32(dp) == kNewStateMagic && findNewState(dp, dlen, fx, st))
                decodeVSTChunk(fx, st);   // iPlug2 版: 音色も曲の設定も data の中にある
            else
                decodeAUParams((CFDataRef)v, st);
        }
        else if (k == "type" || k == "subtype" || k == "manufacturer") {
            int x = 0;
            if (CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue((CFNumberRef)v, kCFNumberIntType, &x);
            st.comments.push_back("au." + k + " = " + fourcc(x));
        }
        else if (k == "version" || k == "name") {
            std::string s;
            if (CFGetTypeID(v) == CFStringGetTypeID()) s = quote(cfToStd((CFStringRef)v));
            else if (CFGetTypeID(v) == CFNumberGetTypeID()) { long x = 0; CFNumberGetValue((CFNumberRef)v, kCFNumberLongType, &x); s = fmtI(x); }
            else s = cfTypeName(v);
            st.comments.push_back("au." + k + " = " + s);
        }
        else if (k.size() == 5 && sscanf(k.c_str(), "pg%3d%c", &pgnum, &tail) == 1 && CFGetTypeID(v) == CFDictionaryGetTypeID()) {
            decodeAUProg(pgnum, (CFDictionaryRef)v, st);
        }
        else if (const PropertyDescription *d = findPropByKey(k, false)) {
            st.song[k] = fmtCFValue(v, *d);
        }
        else {
            st.notes.push_back("unknown key " + quote(k) + " (" + cfTypeName(v) + ")");
        }
    }
}

static CFPropertyListRef loadPlist(const Bytes &b)
{
    CFDataRef data = CFDataCreate(NULL, b.data(), b.size());
    CFPropertyListRef pl = CFPropertyListCreateWithData(NULL, data, kCFPropertyListImmutable, NULL, NULL);
    CFRelease(data);
    if (!pl || CFGetTypeID(pl) != CFDictionaryGetTypeID()) die("not a plist dictionary");
    return pl;
}

// ---------------------------------------------------------------------------
// VST2 (fxb/fxp と C700 独自チャンク)

static FxFile parseFx(const Bytes &b, State *st)
{
    FxFile fx;
    if (b.size() >= 12 && be32(&b[0]) == 'CcnK') {
        uint32_t magic = be32(&b[8]);
        size_t sizePos = 0;
        if (magic == 'FBCh') { fx.isPreset = false; sizePos = 156; }
        else if (magic == 'FPCh') { fx.isPreset = true; sizePos = 56; }
        else die("unsupported fx type %s (only chunk-based FBCh/FPCh)", fourcc(magic).c_str());
        if (b.size() < sizePos + 4) die("truncated fx header");
        fx.chunkSize = be32(&b[sizePos]);
        fx.chunk = &b[sizePos + 4];
        if (sizePos + 4 + fx.chunkSize > b.size()) die("truncated fx chunk");
        if (st) {
            st->comments.push_back("vst.fxMagic = " + fourcc(magic));
            st->comments.push_back("vst.fxID = " + fourcc(be32(&b[16])));
            st->comments.push_back("vst.fxVersion = " + fmtI(be32(&b[20])));
        }
    }
    else {
        // ホストから取り出した生のチャンク（バンク扱い）
        fx.chunk = b.data();
        fx.chunkSize = b.size();
        if (st) st->comments.push_back("vst.raw chunk");
    }
    return fx;
}

static std::string fmtBinValue(const unsigned char *p, size_t n, const PropertyDescription &d)
{
    switch (d.dataType) {
        case propertyDataTypeFloat32:
            if (n == 4) { float f; memcpy(&f, p, 4); return fmtF(f); }
            break;
        case propertyDataTypeDouble:
            if (n == 8) { double f; memcpy(&f, p, 8); return fmtD(f); }
            break;
        case propertyDataTypeInt32:
        case propertyDataTypeBool:      // VST では bool も int で保存される
            if (n <= 4) { int32_t i = 0; memcpy(&i, p, n); return fmtI(d.dataType == propertyDataTypeBool ? (i != 0) : i); }
            break;
        case propertyDataTypeString:
        case propertyDataTypeFilePath: {
            size_t len = strnlen((const char *)p, n);
            return quote(std::string((const char *)p, len));
        }
        case propertyDataTypeVariableData:
            return fmtData(p, n);
        default:
            break;
    }
    return "!size=" + fmtI((long)n) + " type=" + fmtI(d.dataType);
}

static void decodeVSTProg(int pgnum, const unsigned char *p, size_t len, State &st)
{
    std::map<std::string, std::string> &pg = st.progs[pgnum];
    size_t pos = 0;
    // C700Kernel::RestorePGDataFromChunk と同じ終了条件（残りがヘッダ以上ある間）
    while (len >= pos + 8) {
        int type = le32(p + pos), size = le32(p + pos + 4);
        pos += 8;
        if (size < 0 || pos + size > len) { st.notes.push_back("pg" + fmtI(pgnum) + " truncated chunk " + fmtI(type)); return; }
        const PropertyDescription *d = findProp(type);
        if (d && d->saveToProg) pg[d->savekey] = fmtBinValue(p + pos, size, *d);
        else st.notes.push_back("pg" + fmtI(pgnum) + " unknown chunk id=" + fmtI(type) + " size=" + fmtI(size));
        pos += size;
    }
    if (pos != len) st.notes.push_back("pg" + fmtI(pgnum) + " trailing bytes=" + fmtI(long(len - pos)));
}

static void decodeVSTChunk(FxFile fx, State &st)
{
    // 旧形式のチャンクの先頭はパラメータ0のチャンク（id=0）か音色のチャンク。それ以外なら新しい形式を探す
    if (fx.chunkSize >= 4 && !fx.realParams) {
        int32_t first = le32(fx.chunk);
        if (first == kNewStateMagic || first == 'pfft') {
            if (!findNewState(fx.chunk, fx.chunkSize, fx, st)) { st.notes.push_back("new-format header without C7ST state"); return; }
        }
    }
    const unsigned char *p = fx.chunk;
    size_t len = fx.chunkSize, pos = 0;
    // C700VST::setChunk と同じ終了条件（残りがヘッダより大きい間）
    while (len > pos + 8) {
        int type = le32(p + pos), size = le32(p + pos + 4);
        pos += 8;
        if (size < 0 || pos + size > len) { st.notes.push_back("truncated chunk " + fmtI(type)); return; }
        const unsigned char *d = p + pos;
        if (type < kNumberOfParameters && !fx.isPreset) {
            if (size == 4) {
                float v; memcpy(&v, d, 4);
                float real = fx.realParams ? v : ConvertFromVSTValue(v, C700Parameters::GetParameterMin(type), C700Parameters::GetParameterMax(type));
                st.params[type] = fmtF(real);
            }
            else st.notes.push_back("param " + fmtI(type) + " bad size " + fmtI(size));
        }
        else if (type == CKID_PROGRAM_TOTAL) {
            st.comments.push_back("vst.totalprogs = " + fmtI(size == 4 ? le32(d) : -1));
        }
        else if (type >= CKID_PROGRAM_DATA && type < CKID_PROGRAM_DATA + 128) {
            decodeVSTProg(type - CKID_PROGRAM_DATA, d, size, st);
        }
        else if (const PropertyDescription *pd = findProp(type)) {
            if (pd->saveToSong) st.song[pd->savekey] = fmtBinValue(d, size, *pd);
            else st.notes.push_back("ignored chunk " + quote(pd->savekey) + " id=" + fmtI(type));
        }
        else {
            st.notes.push_back("unknown chunk id=" + fmtI(type) + " size=" + fmtI(size));
        }
        pos += size;
    }
    if (pos != len) st.notes.push_back("trailing bytes=" + fmtI(long(len - pos)));
}

// ---------------------------------------------------------------------------
// dump

static int cmdDump(const char *path)
{
    Bytes b;
    if (!readFile(path, b)) die("cannot read %s", path);
    State st;
    if (b.size() >= 4 && be32(&b[0]) == 'CcnK') {
        st.comments.push_back("format = vst");
        decodeVSTChunk(parseFx(b, &st), st);
    }
    else if ((b.size() >= 5 && memcmp(&b[0], "<?xml", 5) == 0) || (b.size() >= 6 && memcmp(&b[0], "bplist", 6) == 0)) {
        st.comments.push_back("format = au");
        CFPropertyListRef pl = loadPlist(b);
        decodeAU((CFDictionaryRef)pl, st);
        CFRelease(pl);
    }
    else {
        st.comments.push_back("format = vst");
        decodeVSTChunk(parseFx(b, &st), st);
    }
    printState(st, stdout);
    return 0;
}

// ---------------------------------------------------------------------------
// プラグインのロード

static CFBundleRef loadBundle(const char *path)
{
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, strlen(path), true);
    CFBundleRef bundle = CFBundleCreate(NULL, url);
    CFRelease(url);
    if (!bundle) die("cannot open bundle %s", path);
    CFErrorRef err = NULL;
    if (!CFBundleLoadExecutableAndReturnError(bundle, &err)) {
        if (err) { CFStringRef d = CFErrorCopyDescription(err); fprintf(stderr, "%s\n", cfToStd(d).c_str()); }
        die("cannot load executable of %s", path);
    }
    return bundle;
}

static OSType fourccFromCF(CFTypeRef v)
{
    std::string s = (v && CFGetTypeID(v) == CFStringGetTypeID()) ? cfToStd((CFStringRef)v) : "";
    if (s.size() != 4) die("bad fourcc in AudioComponents");
    return (OSType(uint8_t(s[0])) << 24) | (OSType(uint8_t(s[1])) << 16) | (OSType(uint8_t(s[2])) << 8) | uint8_t(s[3]);
}

static int cmdAURoundtrip(const char *bundlePath, const char *in, const char *out)
{
    CFBundleRef bundle = loadBundle(bundlePath);
    CFArrayRef comps = (CFArrayRef)CFBundleGetValueForInfoDictionaryKey(bundle, CFSTR("AudioComponents"));
    if (!comps || CFArrayGetCount(comps) < 1) die("no AudioComponents in %s", bundlePath);
    CFDictionaryRef c0 = (CFDictionaryRef)CFArrayGetValueAtIndex(comps, 0);

    AudioComponentDescription desc = {};
    desc.componentType = fourccFromCF(CFDictionaryGetValue(c0, CFSTR("type")));
    desc.componentSubType = fourccFromCF(CFDictionaryGetValue(c0, CFSTR("subtype")));
    desc.componentManufacturer = fourccFromCF(CFDictionaryGetValue(c0, CFSTR("manufacturer")));
    std::string factoryName = cfToStd((CFStringRef)CFDictionaryGetValue(c0, CFSTR("factoryFunction")));
    CFStringRef fname = CFStringCreateWithCString(NULL, factoryName.c_str(), kCFStringEncodingUTF8);
    AudioComponentFactoryFunction factory = (AudioComponentFactoryFunction)CFBundleGetFunctionPointerForName(bundle, fname);
    CFRelease(fname);
    if (!factory) die("factory function %s not found", factoryName.c_str());

    // インストール済みの C700 ではなく、指定したバンドルのものを使うため、返されたハンドルから直接生成する
    AudioComponent comp = AudioComponentRegister(&desc, CFSTR("c700state: C700"), 0x7fffffff, factory);
    if (!comp) die("AudioComponentRegister failed");
    AudioComponentInstance au = NULL;
    if (AudioComponentInstanceNew(comp, &au) != noErr || !au) die("AudioComponentInstanceNew failed");

    if (AudioUnitInitialize(au) != noErr) fprintf(stderr, "c700state: warning: AudioUnitInitialize failed\n");

    Bytes b;
    if (!readFile(in, b)) die("cannot read %s", in);
    CFPropertyListRef pl = loadPlist(b);
    OSStatus res = AudioUnitSetProperty(au, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &pl, sizeof(pl));
    if (res != noErr) die("restoring ClassInfo failed (%s)", fmtI(res).c_str());
    CFRelease(pl);

    CFPropertyListRef outPl = NULL;
    UInt32 size = sizeof(outPl);
    res = AudioUnitGetProperty(au, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &outPl, &size);
    if (res != noErr || !outPl) die("saving ClassInfo failed (%s)", fmtI(res).c_str());
    CFDataRef xml = CFPropertyListCreateData(NULL, outPl, kCFPropertyListXMLFormat_v1_0, 0, NULL);
    if (!writeFile(out, CFDataGetBytePtr(xml), CFDataGetLength(xml))) die("cannot write %s", out);
    CFRelease(xml);
    CFRelease(outPl);

    AudioUnitUninitialize(au);
    AudioComponentInstanceDispose(au);
    return 0;
}

// プラグインからホストへのパラメータ変更の通知の回数（環境変数 C700STATE_TRACE があれば終了時に表示する）。
// 状態の復元中には通知しないことを確かめるため
static int gAutomateCount = 0, gBeginEditCount = 0, gEndEditCount = 0;

static VstIntPtr VSTCALLBACK hostCallback(AEffect *, VstInt32 opcode, VstInt32, VstIntPtr, void *, float)
{
    switch (opcode) {
        case audioMasterAutomate:      gAutomateCount++; return 0;
        case audioMasterBeginEdit:     gBeginEditCount++; return 0;
        case audioMasterEndEdit:       gEndEditCount++; return 0;
        case audioMasterVersion:       return 2400;
        case audioMasterGetSampleRate: return 44100;
        case audioMasterGetBlockSize:  return 512;
        default:                       return 0;
    }
}

static int cmdVSTRoundtrip(const char *bundlePath, const char *in, const char *out)
{
    typedef AEffect *(*VSTMain)(audioMasterCallback);
    CFBundleRef bundle = loadBundle(bundlePath);
    VSTMain entry = (VSTMain)CFBundleGetFunctionPointerForName(bundle, CFSTR("VSTPluginMain"));
    if (!entry) entry = (VSTMain)CFBundleGetFunctionPointerForName(bundle, CFSTR("main_macho"));
    if (!entry) die("VST entry point not found in %s", bundlePath);
    AEffect *e = entry(hostCallback);
    if (!e || e->magic != kEffectMagic) die("not a VST2 plugin");

    e->dispatcher(e, effOpen, 0, 0, NULL, 0);
    e->dispatcher(e, effSetSampleRate, 0, 0, NULL, 44100.0f);
    e->dispatcher(e, effSetBlockSize, 0, 512, NULL, 0);

    Bytes b;
    if (!readFile(in, b)) die("cannot read %s", in);
    FxFile fx = parseFx(b, NULL);
    e->dispatcher(e, effSetChunk, fx.isPreset ? 1 : 0, (VstIntPtr)fx.chunkSize, (void *)fx.chunk, 0);

    void *chunk = NULL;
    VstIntPtr size = e->dispatcher(e, effGetChunk, fx.isPreset ? 1 : 0, 0, &chunk, 0);
    if (size <= 0 || !chunk) die("effGetChunk returned no data");

    // fxb/fxp として書き出す（ヘッダはビッグエンディアン）
    Bytes o;
    putBe32(o, 'CcnK');
    putBe32(o, 0);  // 後で埋める
    if (fx.isPreset) {
        putBe32(o, 'FPCh');
        putBe32(o, 1);
        putBe32(o, e->uniqueID);
        putBe32(o, e->version);
        putBe32(o, e->numParams);
        char name[28] = {};
        e->dispatcher(e, effGetProgramName, 0, 0, name, 0);
        name[27] = 0;
        o.insert(o.end(), name, name + 28);
    }
    else {
        putBe32(o, 'FBCh');
        putBe32(o, 1);
        putBe32(o, e->uniqueID);
        putBe32(o, e->version);
        putBe32(o, e->numPrograms);
        o.insert(o.end(), 128, 0);
    }
    putBe32(o, (uint32_t)size);
    o.insert(o.end(), (unsigned char *)chunk, (unsigned char *)chunk + size);
    uint32_t byteSize = (uint32_t)(o.size() - 8);
    o[4] = byteSize >> 24; o[5] = byteSize >> 16; o[6] = byteSize >> 8; o[7] = byteSize;
    if (!writeFile(out, o.data(), o.size())) die("cannot write %s", out);

    e->dispatcher(e, effClose, 0, 0, NULL, 0);
    if (getenv("C700STATE_TRACE"))
        fprintf(stderr, "host notifications: automate=%d beginEdit=%d endEdit=%d\n", gAutomateCount, gBeginEditCount, gEndEditCount);
    return 0;
}

// ---------------------------------------------------------------------------

int main(int argc, char **argv)
{
    createPropertyParamMap(gProps);

    if (argc == 3 && strcmp(argv[1], "dump") == 0) return cmdDump(argv[2]);
    if (argc == 5 && strcmp(argv[1], "au-roundtrip") == 0) return cmdAURoundtrip(argv[2], argv[3], argv[4]);
    if (argc == 5 && strcmp(argv[1], "vst-roundtrip") == 0) return cmdVSTRoundtrip(argv[2], argv[3], argv[4]);

    fprintf(stderr,
            "usage:\n"
            "  c700state dump <file.aupreset|file.fxb|file.fxp|raw chunk>\n"
            "  c700state au-roundtrip  <C700.component> <in.aupreset> <out.aupreset>\n"
            "  c700state vst-roundtrip <C700.vst> <in.fxb|in.fxp> <out.fxb|out.fxp>\n");
    return 2;
}
