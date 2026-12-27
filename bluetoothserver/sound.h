#ifndef SOUND_H
#define SOUND_H
#include <alsa/asoundlib.h>
#include "zsp.h"
#include "Thread.h"

#define SOUND_FUNC_NUM_HORN     1
#define SOUND_FUNC_NUM_WHISTLE  2

class PlayAsync;

class Sound {
public:
	Sound() : handle(NULL) {Sound::soundObjects++; } ;
	virtual ~Sound();
	void init(int mode=0);
	void close(bool waitDone=true);

	void setBufferSize(int frames);
	void setBlocking(bool blocking);
	void playSingleSound(int index);

	int writeSound(const std::string &data, int startpos=0);

	static void loadSoundFiles(SoundType *soundFiles);
	static void loadWavFile(const std::string &filename, std::string &out, int volumeLevel);
	static void resampleX2(const std::string &in, std::string &out);

	static void setMasterVolume(int volume);
	static int getMasterVolume();
	void dump_sw() {
		snd_output_t* out;
		snd_output_stdio_attach(&out, stderr, 0);
		snd_pcm_dump_sw_setup(this->handle, out);
	}
	static int sample_rate;
protected:
	// jedes Sound objekt hat eigenes Handle 20150831: am raspi kamma das default device ohne probleme öfters aufmachen
	snd_pcm_t *handle;

	// die wav files solten alle im selben format sein ...
	static snd_pcm_format_t bits;

	friend class PlayAsync;
	friend class Sample;
	static void loadSoundFile(const std::string &fileName, std::string &dst, int volumeLevel);
	static int soundObjects;
	Mutex mutex;
	int lastSample{0x79};
};

class PlayAsyncData : public Thread {
public:
	// Thread(true) -> löscht sich nach abspielende von alleine
	PlayAsyncData(const Sample &sample, int position) : Thread(true), sample(sample), position(position) {};
	const Sample &sample;
	int position;
	void run();
	virtual const char *which() { return "PlayAsyncData"; };
	// muss beim parent das -> data auf NULL setzen sonst free after use
	PlayAsync *parent;
};

class PlayAsync {
public:
	//PlayAsync(int soundIndex);
	PlayAsync(const Sample &sample);
	/// *data wird nach abspielen deleted
	PlayAsync(PlayAsyncData *data);
	PlayAsync() : data(NULL) {};
	~PlayAsync() {
		if(this->data != NULL) {
			if(data->isRunning()) {
				DEBUGF("~PlayAsync() cancel");
				data->parent=NULL;
				data->cancel(false); // wegen autodelete vom PlayAsyncData macht der selbst ein delete data
			}
		}
	}
	void play(PlayAsyncData *data);
	// geht nur mit play
	bool isPlaying() { return this->data != NULL && this->data->isRunning();};
	void dump();
	PlayAsyncData *data;
};

class FahrSoundPlayFuncAsyncData : public PlayAsyncData {
public:
	FahrSoundPlayFuncAsyncData(const Sample &sample, int func) : PlayAsyncData(sample,0), func(func) {
	//	printf("FahrSoundPlayFuncAsyncData::FahrSoundPlayFuncAsyncData =======================================\n");
	};
	void run();
private:
	int func;
};

/**
 * spielt sound entsprechend lokdef[0] ab
 */
class FahrSound : public Thread {
public:
	// Sound(SoundSet soundSet);
	FahrSound() : doRun(false), currFahrstufe(-1), currSpeed(0) { };
	virtual ~FahrSound();
	void start();
	void cancel();
	void run();
	void startPlayFuncSound();
	void setFahrstufe(int fahrstufe) { this->currFahrstufe = fahrstufe; } ;
	void diOutloop();
	void steamOutloop();


	// static void loadSoundFiles(SoundType *soundFiles);
	// static void loadSoundFile(const std::string &fileName, std::string &dst);
	// static void loadWavFile(std::string filename, std::string &out);

	bool doRun;
	int currFahrstufe; // -1 aus, 0 stop, 1 ... n fahren
	int currSpeed;
	virtual const char *which() { return "FahrSound"; };
private:

public:
	static SoundType *soundFiles;
	static bool soundFilesLoaded; // in soundFiles stehen zuerst nur die dateinamen
	int SOUND_FUNC_NUM_ENABLE=-1;
};

extern FahrSound clientFahrSound;

#endif
