/*
 *  C700Kernel.h
 *  C700
 *
 *  Created by osoumen on 12/10/12.
 *  Copyright 2012 __MyCompanyName__. All rights reserved.
 *
 */

#pragma once

#include "C700defines.h"
#include "C700Driver.h"
#include "C700Parameters.h"
#include "C700Properties.h"
#include "ChunkReader.h"
#include "PlayerCodeReader.h"

class C700Kernel : public C700Parameters
{
public:
	C700Kernel();
	virtual ~C700Kernel();
	
	void			Reset();
	
	void			SetSampleRate( double samplerate ) {
        mSampleRate = samplerate;
        mDriver.SetSampleRate(samplerate);
    }
	void			SetTempo( double tempo );       // 毎フレームRenderを呼ぶ前に呼び出す
    void            SetCurrentSampleInTimeLine( double currentSample ); // 毎フレームRenderを呼ぶ前に呼び出す
    void            SetIsPlaying( bool isPlaying );
	virtual float	GetParameter( int id );
	virtual bool	SetParameter( int id, float value );

	float			GetPropertyValue( int inID );
    double          GetPropertyDoubleValue( int inID );
    int             GetPropertyPtrDataSize( int inID );
    const void      *GetPropertyPtrValue( int inID );
    bool            GetPropertyStructValue( int inID, void *outData );
	bool			SetPropertyValue( int inID, float value );
    bool            SetPropertyDoubleValue( int inID, double value );
	bool			SetPropertyPtrValue( int inID, const void *inPtr, int size );
	const BRRData	*GetBRRData();
	const BRRData	*GetBRRData(int prog);
	bool			SetBRRData( const unsigned char *data, int size, int prog=-1, bool reset=true, bool notify=true );
	
	static int		GetPresetNum();
	static const char	*GetPresetName( int num );
	bool			SelectPreset( int num );
	
	void			Render( unsigned int frames, float *output[2] );
	
	void			HandleNoteOn( int ch, int note, int vel, int uniqueID, int inFrame );
	void			HandleNoteOff( int ch, int note, int uniqueID, int inFrame );
	void			HandlePitchBend( int ch, int pitch1, int pitch2, int inFrame );
	void			HandleControlChange( int ch, int controlNum, int value, int inFrame );
	void			HandleProgramChange( int ch, int pg, int inFrame );
	void			HandleResetAllControllers( int ch, int inFrame );
	void			HandleAllNotesOff( int ch, int inFrame );
	void			HandleAllSoundOff( int ch, int inFrame );
	
	C700Driver	*GetDriver() { return &mDriver; }
	
	void			SetPropertyNotifyFunc( void (*func) (int propID, void* userData), void* userData );
	void			SetParameterSetFunc( void (*func) (int paramID, float value, void* userData) , void* userData );
	
	const InstParams* GetVP() { return mVPset; }
    void              SetVP(int pg, const InstParams *vp) {
		BRRData temp = *mVPset[pg].getBRRData();
		mVPset[pg] = *vp;
		mVPset[pg].setBRRData(&temp);
		mDriver.RefreshKeyMap();
	}
    
    void            CorrectLoopFlagForSave(int pgnum);
    
    double          GetProcessDelayTime() { return mDriver.GetProcessDelayTime(); }

    void            SetPropertyToChunk(ChunkReader *chunk, const PropertyDescription &prop);
    bool            RestorePropertyFromData(DataBuffer *data, int ckSize, const PropertyDescription &prop);
#if AU
    static void     AddNumToDictionary(CFMutableDictionaryRef dict, CFStringRef key, int value);
    static void     AddFloatToDictionary(CFMutableDictionaryRef dict, CFStringRef key, float value);
    static void     AddDoubleToDictionary(CFMutableDictionaryRef dict, CFStringRef key, double value);
    static void     AddBooleanToDictionary(CFMutableDictionaryRef dict, CFStringRef key, bool value);
    void            AddStringToDictionary(CFMutableDictionaryRef dict, CFStringRef key, const char *string);
    void            AddFilePathToDictionary(CFMutableDictionaryRef dict, CFStringRef key, const char *path);
    void            AddDataToDictionary(CFMutableDictionaryRef dict, CFStringRef key, const void *data, int size);
    void            SetPropertyToDict(CFMutableDictionaryRef dict, const PropertyDescription &prop);
    int             CreatePGDataDic(CFDictionaryRef *data, int pgnum);
    bool            RestorePropertyFromDict(CFDictionaryRef dict, const PropertyDescription &prop);
    void            RestorePGDataDic(CFPropertyListRef data, int pgnum);

    // AU版の保存と復元。パラメータ（"data"キー）はAUBaseが扱うので、ここでは音色と曲ごとの設定だけを扱う
    void            SaveStateToDict(CFMutableDictionaryRef dict);
    void            RestoreStateFromDict(CFDictionaryRef dict);
#endif
    bool            SetPGDataToChunk(ChunkReader *chunk, int pgnum);
    int             GetPGChunkSize( int pgnum );
    bool            RestorePGDataFromChunk( ChunkReader *chunk, int pgnum );

    // VST版のチャンク形式（fxb/fxpと同じ）での保存と復元。ホストに依存しない
    // パラメータは正規化値(0～1)で保存する。realParamValuesがtrueなら実際の値で保存する（新しい保存形式用）
    // 返したChunkReaderは呼び出し側でdeleteする
    ChunkReader     *CreateStateChunk( bool isPreset, bool realParamValues=false );
    // パラメータはsetParamを通して設定する（ホスト側の通知などを行わせるため）
    // 値は保存されていたまま（VST版の形式なら正規化値）渡す
    void            RestoreStateChunk( const void *data, int byteSize, bool isPreset,
                                       void (*setParam)(int paramID, float value, void *userData), void *userData );
	void			BeginRestorePGData() { mInRestoreParameters = true; }
	void			EndRestorePGData() { mInRestoreParameters = false; }
    // Omniモード。MIDIのチャンネルを1chにするのはプラグイン側（C700Plugin::HandleMidi）
    bool    IsOmniMode() const { return mOmniMode; }
    // Multi Bankの実際の設定。OmniモードではB〜Dは使わない
    bool    IsMultiBankOn(int bank) const;
    // 実機（メインスレッドから呼ぶ）。連携の子は親に譲るため使わないようにする
	bool	IsHwAvailable() { return mDriver.GetDsp()->IsHwAvailable(); }
	void	SetHwEnabled(bool enable) { mDriver.GetDsp()->SetHwEnabled(enable); }
	void	RetryHw() { mDriver.GetDsp()->RetryHw(); }
    
private:
	int		GetTotalRAM();
	
	void (*propertyNotifyFunc) (int propID, void* userData);
	void	*propNotifyUserData;
	void (*parameterSetFunc) (int paramID, float value, void* userData);
	void	*paramSetUserData;
	
	int					mEditProg;		// 編集中のプログラムNo.
	int					mEditChannel;	// 編集中のチャンネル
	bool				mOmniMode = false;	// 全MIDIchを1chとして扱い、Multi BankはAだけを使う
	float				mUIScale = 1.0f;	// GUIの拡大率（初期設定に保存する）
	bool				mInRestoreGlobal = false;	// 初期設定の読み込み中
	void				ApplyMultiModes();
	int					EmptyProgramBank() const { return mOmniMode ? 1 : 0; }
	void				ResetEmptyProgramBanks();
	double				mTempo;
	// MIDIチャンネルノート別発音数
	int					mOnNotes[16];
	int					mMaxNote[16];
	int					mTotalOnNotes;
	
	InstParams			mVPset[128];
	// エコー
	float				mFilterBand[5];
    
	C700Driver      mDriver;
    
    bool            mIsHwAvailable;
	bool			mInRestoreParameters;
    
    std::map<int, PropertyDescription>  mPropertyParams;
    
    PlayerCodeReader *mCodeFile;
    bool            mGlobalSettingsHasChanged;
    
    double          mCurrentPosInTimeLine;
    bool            mIsPlaying;
    double          mSampleRate;
    
    double          mRecordStartBeatPos;
    double          mRecordLoopStartBeatPos;
    double          mRecordEndBeatPos;
	
    const char		*GetSourceFilePath();
	bool			SetSourceFilePath( const char *path );
	const char		*GetProgramName();
	bool			SetProgramName( const char *pgname );
    
    void            restoreGlobalProperties();
    void            storeGlobalProperties();
    void            getPreferenceFolder(char *outPath, int inSize);
    void            getDocumentsFolder(char *outPath, int inSize);
};
