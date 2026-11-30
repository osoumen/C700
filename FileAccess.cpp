/*
 *  FileAccess.cpp
 *  C700
 *
 *  Created by osoumen on 12/10/10.
 *  Copyright 2012 __MyCompanyName__. All rights reserved.
 *
 */

#include "FileAccess.h"
#include <string.h>

//-----------------------------------------------------------------------------
FileAccess::FileAccess( const char *path, bool isWriteable, int pathLenMax )
: mIsWriteable( isWriteable )
, mIsLoaded( false )
, mPathLenMax( pathLenMax )
{
    mPath = new char[pathLenMax];
	SetFilePath( path );
}

//-----------------------------------------------------------------------------
FileAccess::~FileAccess()
{
    delete mPath;
}

//-----------------------------------------------------------------------------
void FileAccess::SetFilePath( const char *path )
{
	if ( path ) {
		strncpy(mPath, path, mPathLenMax-1);
	}
}

// ファイルパスの補助関数（GUIUtils.cpp から移動。GUI なしのビルドでも使うため）
//-----------------------------------------------------------------------------
void getFileNameParentPath( const char *path, char *out, int maxLen )
{
#if MAC
	CFURLRef	url = CFURLCreateFromFileSystemRepresentation(NULL, (UInt8*)path, strlen(path), false);
	CFURLRef	extlesspath=CFURLCreateCopyDeletingLastPathComponent(NULL, url);
	CFStringRef	filename = CFURLCopyFileSystemPath(extlesspath, kCFURLPOSIXPathStyle);
	CFStringGetCString(filename, out, maxLen-1, kCFStringEncodingUTF8);
	CFRelease(filename);
	CFRelease(extlesspath);
	CFRelease(url);
#else
	// Windowsでの親フォルダパス取得処理
	int	len = static_cast<int>(strlen(path));
	int bcPos = 0;
	for ( int i=0; i<len; i++ ) {
		if (path[i] == '\\') {
			bcPos = i;
		}
	}
	strncpy(out, path, bcPos);
	out[bcPos] = 0;
#endif
}

//-----------------------------------------------------------------------------
void getFileNameDeletingPathExt( const char *path, char *out, int maxLen )
{
#if MAC
	CFURLRef	url = CFURLCreateFromFileSystemRepresentation(NULL, (UInt8*)path, strlen(path), false);
	CFURLRef	extlesspath=CFURLCreateCopyDeletingPathExtension(NULL, url);
	CFStringRef	filename = CFURLCopyLastPathComponent(extlesspath);
	CFStringGetCString(filename, out, maxLen-1, kCFStringEncodingUTF8);
	CFRelease(filename);
	CFRelease(extlesspath);
	CFRelease(url);
#else
	//Windowsでの拡張子、パス除去処理
	int	len = static_cast<int>(strlen(path));
	int extPos = len;
	int bcPos = 0;
	for ( int i=len-1; i>=0; i-- ) {
		if ( path[i] == '.' ) {
			extPos = i;
			break;
		}
	}
	for ( int i=0; i<len; i++ ) {
		if (path[i] == '\\') {
			bcPos = i+1;
		}
	}
	strncpy(out, path+bcPos, extPos-bcPos);
	out[extPos-bcPos] = 0;
#endif
}

//-----------------------------------------------------------------------------
void getFileNameExt( const char *path, char *out, int maxLen )
{
#if MAC
	CFURLRef	url = CFURLCreateFromFileSystemRepresentation(NULL, (UInt8*)path, strlen(path), false);
	CFStringRef	ext = CFURLCopyPathExtension(url);
	CFStringGetCString(ext, out, maxLen-1, kCFStringEncodingUTF8);
	CFRelease(ext);
	CFRelease(url);
#else
	//Windowsでの拡張子抽出処理
	int	len = static_cast<int>(strlen(path));
	int extPos = len;
	for ( int i=len-1; i>=0; i-- ) {
		if ( path[i] == '.' ) {
			extPos = i+1;
			break;
		}
	}
	strncpy(out, path+extPos, maxLen);
	out[maxLen-1] = 0;
#endif
}
