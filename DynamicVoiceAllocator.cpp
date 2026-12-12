/**
 * @file dynamic_voice_allocator.cpp
 * @brief MIDI発音管理
 * @author osoumen
 * @date 2014/11/30
 */

#include "DynamicVoiceAllocator.h"
#include <assert.h>

//-----------------------------------------------------------------------------
DynamicVoiceAllocator::VoiceStatusList::VoiceStatusList(int numSlots)
{
	mSlots = new VoiceSlotStatus[numSlots];
	mNumSlots = mVoiceLimit = numSlots;
	reset();
}

//-----------------------------------------------------------------------------
DynamicVoiceAllocator::VoiceStatusList::~VoiceStatusList()
{
	delete [] mSlots;
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::VoiceStatusList::reset()
{
	for (int i=0; i<mNumSlots; ++i) {
		mSlots[i].isAlloced = false;
		mSlots[i].isKeyOn = false;
		mSlots[i].midiCh = 0;
		mSlots[i].priority = 0;
		mSlots[i].uniqueId = UNIQUE_ID_NONE;
		mSlots[i].timestamp = 0;
	}
	mTimeStamp = 0;
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::VoiceStatusList::allocVoice(int slot, int midiCh, int prio, int uniqueId)
{
	assert(slot < mNumSlots);
	mSlots[slot].isAlloced = true;
	mSlots[slot].midiCh = midiCh;
	mSlots[slot].priority = prio;
	mSlots[slot].isKeyOn = false;
	mSlots[slot].uniqueId = uniqueId;
	mSlots[slot].timestamp = mTimeStamp;
	mTimeStamp++;
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::VoiceStatusList::removeVoice(int slot)
{
	assert(slot < mNumSlots);
	mSlots[slot].isAlloced = false;
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::VoiceStatusList::changeVoiceLimit(int voiceLimit)
{
	mVoiceLimit = voiceLimit;
	if (mVoiceLimit > mNumSlots) {
		mVoiceLimit = mNumSlots;
	}
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::VoiceStatusList::setKeyOn(int slot)
{
	assert(slot < mNumSlots);
	if (mSlots[slot].isAlloced) {
		mSlots[slot].isKeyOn = true;
	}
}

//-----------------------------------------------------------------------------
bool DynamicVoiceAllocator::VoiceStatusList::isKeyOn(int slot)
{
	assert(slot < mNumSlots);
	return mSlots[slot].isKeyOn;
}

//-----------------------------------------------------------------------------
bool DynamicVoiceAllocator::VoiceStatusList::isAlloced(int slot)
{
	assert(slot < mNumSlots);
	return mSlots[slot].isAlloced;
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::VoiceStatusList::changeState(int slot, int prio, int uniqueId, bool isKeyOn)
{
	mSlots[slot].priority = prio;
	mSlots[slot].uniqueId = uniqueId;
	mSlots[slot].isKeyOn = isKeyOn;
}

//-----------------------------------------------------------------------------
int DynamicVoiceAllocator::VoiceStatusList::getVoiceMidiCh(int slot)
{
	assert(slot < mNumSlots);
	return mSlots[slot].midiCh;
}

//-----------------------------------------------------------------------------
int DynamicVoiceAllocator::VoiceStatusList::getVoiceUniqueId(int slot)
{
	assert(slot < mNumSlots);
	return mSlots[slot].uniqueId;
}

//-----------------------------------------------------------------------------
int	DynamicVoiceAllocator::VoiceStatusList::findFreeVoice(int priorCh)
{
	int time_stamp_max = -1;
	int v = VOICE_UNSET;
	
	if (priorCh == CHANNEL_UNSET) {
		for (int i=0; i<mVoiceLimit; ++i) {
			int time_stamp = mTimeStamp - mSlots[i].timestamp;
			if ((time_stamp > time_stamp_max) &&
				(mSlots[i].isAlloced == false)) {
				time_stamp_max = time_stamp;
				v = i;
			}
		}
	}
	else {
		for (int i=0; i<mVoiceLimit; ++i) {
			if (mSlots[i].midiCh == priorCh) {
				int time_stamp = mTimeStamp - mSlots[i].timestamp;
				if ((time_stamp > time_stamp_max) &&
					(mSlots[i].isAlloced == false)) {
					time_stamp_max = time_stamp;
					v = i;
				}
			}
		}
	}
	return v;
}

//-----------------------------------------------------------------------------
int	DynamicVoiceAllocator::VoiceStatusList::findWeakestVoiceInMidiCh(int midiCh)
{
	// midiChで発音している確保済みのボイスのうち優先度が最小でタイムスタンプが最古のものを探す
	// 同じmidiChのボイスが見つからなければ VOICE_UNSET を返す
	
	int time_stamp_max = -1;
	int v = VOICE_UNSET;
	int prio_min = 0x7fff;
	
	for (int i=0; i<mVoiceLimit; ++i) {
		if ((mSlots[i].midiCh == midiCh) &&
			(mSlots[i].isAlloced == true) &&
			(mSlots[i].priority <= prio_min)) {
			int time_stamp = mTimeStamp - mSlots[i].timestamp;
			if (time_stamp > time_stamp_max) {
				v = i;
				time_stamp_max = time_stamp;
				prio_min = mSlots[i].priority;
			}
		}
	}
	return v;
}

//-----------------------------------------------------------------------------
int	DynamicVoiceAllocator::VoiceStatusList::findWeakestVoice()
{
	int v = VOICE_UNSET;
	
	// 確保済みの全ボイスのうち優先度が最小で一番古いものを探す
	int time_stamp_max = -1;
	int prio_min = 0x7fff;
	
	for (int i=0; i<mVoiceLimit; ++i) {
		if ((mSlots[i].isAlloced == true) &&
			(mSlots[i].priority <= prio_min)) {
			int time_stamp = mTimeStamp - mSlots[i].timestamp;
			if (time_stamp > time_stamp_max) {
				v = i;
				time_stamp_max = time_stamp;
				prio_min = mSlots[i].priority;
			}
		}
	}
	return v;
}

//-----------------------------------------------------------------------------
int	DynamicVoiceAllocator::VoiceStatusList::findOldestVoiceWithId(int uniqueId, bool alloced)
{
	// uniqueId が一致し、確保済みかどうかが alloced と一致するボイスのうち、一番古いものを探す
	// （発音数の上限の外も探す。上限を下げたときに外されたボイスはまだ鳴っていることがある）
	int time_stamp_max = -1;
	int v = VOICE_UNSET;
	
	for (int i=0; i<mNumSlots; ++i) {
		if ((mSlots[i].uniqueId == uniqueId) &&
			(mSlots[i].isAlloced == alloced)) {
			int time_stamp = mTimeStamp - mSlots[i].timestamp;
			if (time_stamp > time_stamp_max) {
				v = i;
				time_stamp_max = time_stamp;
			}
		}
	}
	return v;
}

//-----------------------------------------------------------------------------
DynamicVoiceAllocator::DynamicVoiceAllocator() :
mVoiceList(MAX_VOICE),
mVoiceLimit(8),
mAllocMode(ALLOC_MODE_OLDEST)
{
	
}

//-----------------------------------------------------------------------------
DynamicVoiceAllocator::~DynamicVoiceAllocator()
{
	
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::Initialize(int voiceLimit)
{
	mVoiceLimit = voiceLimit;
	mVoiceList.changeVoiceLimit(voiceLimit);
	for (int i=0; i<MAX_CHANNELS; i++) {
		mChNoteOns[i] = 0;
		mChLimit[i] = 127;
	}
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::Reset()
{
	for (int i=0; i<MAX_CHANNELS; i++) {
		mChNoteOns[i] = 0;
	}
	mVoiceList.reset();
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::ChangeVoiceLimit(int voiceLimit)
{
	if ( voiceLimit < mVoiceLimit ) {
		//空きボイスリストから削除する
		for ( int i=voiceLimit; i<mVoiceLimit; i++ ) {
			mVoiceList.removeVoice(i);
		}
	}
	mVoiceLimit = voiceLimit;
	mVoiceList.changeVoiceLimit(voiceLimit);
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::SetVoiceAllocMode(VoiceAllocMode mode)
{
	mAllocMode = mode;
}

//-----------------------------------------------------------------------------
int DynamicVoiceAllocator::AllocVoice(int prio, int ch, int uniqueID, int forceVo,
									  int *releasedCh, bool *isLegato)
{
	int v = VOICE_UNSET;
	*releasedCh = CHANNEL_UNSET;
	*isLegato = false;
	
	if (forceVo != VOICE_UNSET) {
		v = forceVo;     // 固定のchを確保
		if (mVoiceList.isAlloced(v)) {
			if (mVoiceList.getVoiceMidiCh(v) == ch) {
				// レガートで鳴らした音
				// キーオン前に２回叩かれた場合は最後のノートオンだけが有効になるように
				if (mVoiceList.isKeyOn(v)) {
					*isLegato = true;
				}
			}
			else {
				// 別のchの発音がすでにある場合
				mVoiceList.removeVoice(v);
				*releasedCh = mVoiceList.getVoiceMidiCh(v);
				mChNoteOns[mVoiceList.getVoiceMidiCh(v)]--;
			}
		}
	}
	else {
		if (mChNoteOns[ch] >= mChLimit[ch]) {
			// ch発音数を超えてたら、そのchの音を一つ止めて次の音を鳴らす
			v = mVoiceList.findWeakestVoiceInMidiCh(ch);
			if (v != VOICE_UNSET) {
				mVoiceList.removeVoice(v);
				*releasedCh = mVoiceList.getVoiceMidiCh(v);
				mChNoteOns[mVoiceList.getVoiceMidiCh(v)]--;
			}
		}
		else {
			// チャンネルリミットが未設定または超えてない場合は、全ボイスから後着優先で優先度の低い音を消す
			if (mAllocMode == ALLOC_MODE_SAMECH) {
				v = mVoiceList.findFreeVoice(ch);
				if (v == VOICE_UNSET) {
					v = mVoiceList.findFreeVoice();
				}
			}
			else {
				v = mVoiceList.findFreeVoice();
			}
			
			if (v == VOICE_UNSET) {
				// 空きボイスが無ければ、Same Channel では同じチャンネルの音から、無ければ全ボイスから奪う
				// （以前は else が無く、同じチャンネルの音を探した結果を全ボイスの結果で上書きしていた）
				if (mAllocMode == ALLOC_MODE_SAMECH) {
					v = mVoiceList.findWeakestVoiceInMidiCh(ch);
				}
				if (v == VOICE_UNSET) {
					v = mVoiceList.findWeakestVoice();
				}
				if (v != VOICE_UNSET) {
					mVoiceList.removeVoice(v);
					*releasedCh = mVoiceList.getVoiceMidiCh(v);
					// 止めたslotの分減らす
					mChNoteOns[mVoiceList.getVoiceMidiCh(v)]--;
				}
			}
		}
	}
	
	if (v != VOICE_UNSET) {
		if (*isLegato == false && !mVoiceList.isAlloced(v)) { // モノモードの同時ノートオン対策
			mChNoteOns[ch]++;
		}
		mVoiceList.allocVoice(v, ch, prio, uniqueID);
	}
	return v;
}

//-----------------------------------------------------------------------------
int DynamicVoiceAllocator::ReleaseVoice(int relPrio, int ch, int uniqueID, int *relVo)
{
	// uniqueIDが一致する確保済みのボイスのうち、一番古いものを解放する（同じノートが重なっていたら先に鳴った方から）。
	// 確保済みかどうかを見ずに番号順に探していたときは、キーオン前に解放された（8ms より短い）ノートのボイスに
	// uniqueId が残っていて、次の同じノートのノートオフでそちらを解放してしまい、鳴っている方が止まらなかった
	int vo = mVoiceList.findOldestVoiceWithId(uniqueID, true);
	if (vo != VOICE_UNSET) {
		mVoiceList.changeState(vo, relPrio, UNIQUE_ID_NONE, false);
		mVoiceList.removeVoice(vo);
		mChNoteOns[ch]--;
		*relVo = vo;
		return 1;
	}
	
	// 確保済みのボイスに無ければ、発音数の上限を下げたときに外された（まだ鳴っている）ボイスを止める。
	// ChangeVoiceLimit は外したボイスの分を mChNoteOns から引いていないので、ここで引く
	vo = mVoiceList.findOldestVoiceWithId(uniqueID, false);
	if (vo != VOICE_UNSET) {
		mVoiceList.changeState(vo, relPrio, UNIQUE_ID_NONE, false);
		mChNoteOns[ch]--;
		*relVo = vo;
		return 1;
	}
	return 0;
}

//-----------------------------------------------------------------------------
bool DynamicVoiceAllocator::ReleaseAllVoices(int ch)
{
	bool stoped = false;
	
	for (int vo=0; vo<MAX_VOICE; ++vo) {
		if (mVoiceList.getVoiceMidiCh(vo) == ch) {
			// 発音数は、確保済みのボイスか、上限を下げたときに外された（まだ鳴っている）ボイスの分だけ減らす
			// （以前は空いているボイスの分も減らしていて、発音数の表示がずれた）
			if (mVoiceList.isAlloced(vo) || mVoiceList.getVoiceUniqueId(vo) != UNIQUE_ID_NONE) {
				mChNoteOns[ch]--;
				stoped = true;
			}
			mVoiceList.changeState(vo, 0, UNIQUE_ID_NONE, false);
			mVoiceList.removeVoice(vo);
		}
	}
	return stoped;
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::SetChLimit(int ch, int value)
{
	mChLimit[ch & (MAX_CHANNELS - 1)] = value;
}

//-----------------------------------------------------------------------------
int DynamicVoiceAllocator::GetChLimit(int ch)
{
	return mChLimit[ch & (MAX_CHANNELS - 1)];
}

//-----------------------------------------------------------------------------
int DynamicVoiceAllocator::GetNoteOns(int ch)
{
	return mChNoteOns[ch & (MAX_CHANNELS - 1)];
}

//-----------------------------------------------------------------------------
void DynamicVoiceAllocator::SetKeyOn(int vo)
{
	mVoiceList.setKeyOn(vo);
}

//-----------------------------------------------------------------------------
bool DynamicVoiceAllocator::IsKeyOn(int vo)
{
	return mVoiceList.isKeyOn(vo);
}

//-----------------------------------------------------------------------------
bool DynamicVoiceAllocator::IsPlayingVoice(int v)
{
	return mVoiceList.isAlloced(v);
}
