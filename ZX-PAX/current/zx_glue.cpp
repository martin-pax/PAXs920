// zx_glue.cpp — tenke C API nad jadrem unrealspeccyp (djdron/unrealspeccyp) pro PAX frontend zx.c.
// Jadro bezi bez UI/SDL (jako jeho "benchmark" platforma): Handler()->OnInit/OnLoop/OnOpenFile,
// obraz = 320x240 bajtu (index barvy 0..15), zvuk = eSoundMixer (S16 stereo).
// Klavesnici ZX skladame kazdy snimek znovu ze stavu, ktery posle frontend (vic zdroju naraz).

#include "../unrealspeccy/std.h"
#include "../unrealspeccy/platform/platform.h"
#include "../unrealspeccy/platform/io.h"
#include "../unrealspeccy/speccy.h"
#include "../unrealspeccy/devices/memory.h"
#include "../unrealspeccy/devices/ula.h"
#include "../unrealspeccy/devices/input/keyboard.h"
#include "../unrealspeccy/devices/input/kempston_joy.h"
#include "../unrealspeccy/devices/input/tape.h"
#include "../unrealspeccy/tools/options.h"
#include "../unrealspeccy/tools/sound_mixer.h"

using namespace xPlatform;

// eKeyboard::KeyState je protected -> zpristupnime pres potomka (zadna data navic)
struct eKbdAccess : public eKeyboard
{
	void Clear() { Reset(); }
	void Key(char k, bool down) { KeyState(k, down); }
};

static eSoundMixer mixer;

template<class T> static void SetOpt(const char* name, const T& v)
{
	xOptions::eOption<T>* o = xOptions::eOption<T>::Find(name);
	if(o) { o->Set(v); o->Apply(); }
}

extern "C" {

void zxc_init(const char* profile_dir, int sample_rate)
{
	xIo::SetProfilePath(profile_dir);
	Handler()->OnInit();
	Handler()->AudioSetSampleRate(sample_rate);
	SetOpt<bool>("fast tape", true);
	SetOpt<bool>("auto play image", true);
	xOptions::eOptionB* vol = xOptions::eOptionB::Find("volume");
	if(vol) vol->Value("100%");
}
void zxc_done(void)
{
	Handler()->OnDone();
}
void zxc_model48(int is48)
{
	SetOpt<bool>("mode 48k", is48 != 0);   // Apply() = reset
}
void zxc_reset(void)
{
	Handler()->OnAction(A_RESET);
}
int zxc_open(const char* path)
{
	return Handler()->OnOpenFile(path) ? 1 : 0;
}
int zxc_save(const char* path)
{
	return Handler()->OnSaveFile(path) ? 1 : 0;
}
// 1 = pasku lze prehravat, 2 = hraje; vraci novy stav po prepnuti
int zxc_tape_toggle(void)
{
	switch(Handler()->OnAction(A_TAPE_TOGGLE))
	{
	case AR_TAPE_STARTED: return 2;
	case AR_TAPE_STOPPED: return 1;
	default: return 0;
	}
}
int zxc_tape_state(void)
{
	switch(Handler()->OnAction(A_TAPE_QUERY))
	{
	case AR_TAPE_STARTED: return 2;
	case AR_TAPE_STOPPED: return 1;
	default: return 0;
	}
}
// Prave zobrazovana obrazovka ZX (6144 B bitmapa + 768 B atributy): RAM5, u 128K pripadne stinova RAM7
const unsigned char* zxc_screen(void)
{
	eSpeccy* s = Handler()->Speccy();
	bool first = s->Device<eUla>()->FirstScreen();
	return s->Memory()->Get(first ? eMemory::P_RAM5 : eMemory::P_RAM7);
}
void zxc_frame(void)
{
	Handler()->OnLoop();
}
const unsigned char* zxc_video(void)
{
	return (const unsigned char*)Handler()->VideoData();
}
// keys = znaky ZX klaves podle jadra: '0'-'9', 'A'-'Z', 'e' ENTER, ' ' SPACE, 'c' CAPS SHIFT, 's' SYMBOL SHIFT
void zxc_keys(const char* keys, int n)
{
	eKbdAccess* k = (eKbdAccess*)Handler()->Speccy()->Device<eKeyboard>();
	k->Clear();
	for(int i = 0; i < n; ++i)
		k->Key(keys[i], true);
}
// Kempston: bit0 vpravo, bit1 vlevo, bit2 dolu, bit3 nahoru, bit4 fire
void zxc_kempston(int bits)
{
	static const char keys[5] = { 'r', 'l', 'd', 'u', 'f' };
	eKempstonJoy* j = Handler()->Speccy()->Device<eKempstonJoy>();
	for(int i = 0; i < 5; ++i)
		j->OnKey(keys[i], (bits >> i) & 1);
}
// Zvuk za posledni snimek(y): stereo S16 -> mono, max 'max' vzorku do out. Vraci pocet.
int zxc_audio(short* out, int max)
{
	mixer.Update();
	int frames = mixer.Ready() / 4;
	if(frames > max) frames = max;
	const short* s = (const short*)mixer.Ptr();
	for(int i = 0; i < frames; ++i)
		out[i] = (short)(((int)s[2*i] + s[2*i + 1]) / 2);
	mixer.Use(frames * 4);
	return frames;
}
void zxc_audio_drop(void)
{
	mixer.Update();
	mixer.Use(mixer.Ready());
}

}
//extern "C"
