/*
	Copyright (C) 2006-2015 DeSmuME team

	This file is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 2 of the License, or
	(at your option) any later version.

	This file is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with the this software.  If not, see <http://www.gnu.org/licenses/>.
*/

#include "sndxa2.h"
#include "directx/XAudio2.h"
#include <windows.h>
#include <algorithm>

#include "types.h"
#include "windriver.h"
#include "perfprofiler.h"

int SNDXA2Init(int buffersize);
void SNDXA2DeInit();
void SNDXA2UpdateAudio(s16 *buffer, u32 num_samples);
u32 SNDXA2GetAudioSpace();
void SNDXA2MuteAudio();
void SNDXA2UnMuteAudio();
void SNDXA2SetVolume(int volume);
void SNDXA2ClearAudioBuffer();

SoundInterface_struct SNDXAUDIO2 = {
	SNDCORE_XAUDIO2,
	"Xaudio2 Interface",
	SNDXA2Init,
	SNDXA2DeInit,
	SNDXA2UpdateAudio,
	SNDXA2GetAudioSpace,
	SNDXA2MuteAudio,
	SNDXA2UnMuteAudio,
	SNDXA2SetVolume,
	SNDXA2ClearAudioBuffer,
};

static IXAudio2SourceVoice *pSourceVoice;
static IXAudio2 *pXAudio2;
static IXAudio2MasteringVoice* pMasterVoice;

static constexpr u32 InitialBlocks = 8;
static constexpr u32 SlotCount = XAUDIO2_MAX_QUEUED_BUFFERS;
static constexpr u32 FrameBytes = sizeof(s16) * 2;

static u32 bufferCapacity;
static u32 slotFrames;
static u32 nextSlot;
static u32 submittedFrames[SlotCount];
static u8 *soundBuffer;
static bool clearingBuffer;

static float soundVolume;
static bool isMuted;

static bool PushBuffer(const u8 *samples, u32 frames)
{
	const u32 bytes = frames * FrameBytes;
	u8 *slot = soundBuffer + size_t(nextSlot) * slotFrames * FrameBytes;
	if (samples)
		memcpy(slot, samples, bytes);
	else
		memset(slot, 0, bytes);

	XAUDIO2_BUFFER buffer = {};
	buffer.AudioBytes = bytes;
	buffer.pAudioData = slot;
	if (FAILED(pSourceVoice->SubmitSourceBuffer(&buffer)))
		return false;

	submittedFrames[nextSlot] = frames;
	nextSlot = (nextSlot + 1) % SlotCount;
	return true;
}

struct VoiceQueue
{
	u32 blocks;
	u32 frames;
};

static VoiceQueue ReadVoiceQueue()
{
	XAUDIO2_VOICE_STATE state;
	pSourceVoice->GetState(&state);
	if (clearingBuffer && state.BuffersQueued == 0)
		clearingBuffer = FAILED(pSourceVoice->Start(0));

	// A fast-forward frame can submit a fraction of a slot. Keep free
	// storage slots separate from the amount of audio in the voice.
	u32 frames = 0;
	for (u32 i = 1; i <= state.BuffersQueued; i++)
		frames += submittedFrames[(nextSlot + SlotCount - i) % SlotCount];
	return {state.BuffersQueued, frames};
}

static u32 WritableFrames(const VoiceQueue &queue)
{
	if (clearingBuffer || queue.frames >= bufferCapacity)
		return 0;
	return std::min(bufferCapacity - queue.frames, (SlotCount - queue.blocks) * slotFrames);
}

int SNDXA2Init(int buffersize)
{
	if (buffersize < int(2 * InitialBlocks))
		return -1;
	HRESULT hr;
	if ( FAILED(hr = XAudio2Create( &pXAudio2, 0 , XAUDIO2_DEFAULT_PROCESSOR ) ) ) {
		MessageBox (NULL, TEXT("XAudio2Create Error\nThis is usually caused by not having a recent DirectX release installed."),
			TEXT("Error"),
			MB_OK | MB_ICONINFORMATION);
		return -1;
	}

	if ( FAILED(hr = pXAudio2->CreateMasteringVoice( &pMasterVoice, 2, DESMUME_SAMPLE_RATE, 0, 0 , NULL ) ) ) {
		MessageBox (NULL, TEXT("CreateMasteringVoice Error."),
			TEXT("Error"),
			MB_OK | MB_ICONINFORMATION);
		return -1;
	}

	WAVEFORMATEX wfx;
	memset(&wfx, 0, sizeof(wfx));
	wfx.wFormatTag = WAVE_FORMAT_PCM;
	wfx.nChannels = 2;
	wfx.nSamplesPerSec = DESMUME_SAMPLE_RATE;
	wfx.wBitsPerSample = 16;
	wfx.nBlockAlign = (wfx.wBitsPerSample / 8) * wfx.nChannels;
	wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;

	if( FAILED(hr = pXAudio2->CreateSourceVoice(&pSourceVoice, (WAVEFORMATEX*)&wfx,
			XAUDIO2_VOICE_NOSRC, XAUDIO2_DEFAULT_FREQ_RATIO, NULL, NULL, NULL ) ) ) {
		 MessageBox (NULL, TEXT("CreateMasteringVoice Error."),
			TEXT("Error"),
			MB_OK | MB_ICONINFORMATION);
		return -1;
	}

	slotFrames = buffersize / 2 / InitialBlocks;
	bufferCapacity = slotFrames * InitialBlocks;
	soundBuffer = new u8[size_t(SlotCount) * slotFrames * FrameBytes];
	nextSlot = 0;
	clearingBuffer = false;
	isMuted = false;
	soundVolume = 1.0f;

	for (u32 i = 0; i < InitialBlocks; i++)
	{
		if (!PushBuffer(nullptr, slotFrames))
		{
			SNDXA2DeInit();
			return -1;
		}
	}
	if (FAILED(pSourceVoice->Start(0)))
	{
		SNDXA2DeInit();
		return -1;
	}

	return 0;
}

void SNDXA2DeInit()
{
	if(pSourceVoice) {
		pSourceVoice->Stop(0);
		pSourceVoice->DestroyVoice();
		pSourceVoice = NULL;
	}
	if(pMasterVoice) {
		pMasterVoice->DestroyVoice();
		pMasterVoice = NULL;
	}
	if(soundBuffer) {
		delete [] soundBuffer;
		soundBuffer = NULL;
	}
	if(pXAudio2) {
		pXAudio2->Release();
		pXAudio2 = NULL;
	}
}

void SNDXA2UpdateAudio(s16 *buffer, u32 num_samples)
{
	const u64 beginTicks = WinPerfNowTicks();
	if (!pSourceVoice || num_samples == 0)
		return;

	const VoiceQueue queue = ReadVoiceQueue();
	if (queue.blocks == 0 && !clearingBuffer)
		WinPerfAddAudioUnderrun();

	const u32 writable = std::min(num_samples, WritableFrames(queue));
	u32 written = 0;
	const u8 *samples = reinterpret_cast<const u8 *>(buffer);
	while (written < writable)
	{
		const u32 frames = std::min(writable - written, slotFrames);
		if (!PushBuffer(samples + size_t(written) * FrameBytes, frames))
			break;
		written += frames;
	}
	WinPerfAddAudioUpdate(WinPerfNowTicks() - beginTicks, written, queue.frames + written);
}

u32 SNDXA2GetAudioSpace()
{
	return pSourceVoice ? WritableFrames(ReadVoiceQueue()) : 0;
}

u32 SNDXA2GetBufferCapacity()
{
	return pSourceVoice ? bufferCapacity : 0;
}

void SNDXA2MuteAudio()
{
	isMuted = true;
	pSourceVoice->SetVolume(0);
}
void SNDXA2UnMuteAudio()
{
	isMuted = false;
	pSourceVoice->SetVolume(soundVolume);
}
void SNDXA2SetVolume(int volume)
{
	soundVolume = volume/100.0f;
	if(!isMuted)
		pSourceVoice->SetVolume(soundVolume);
}
void SNDXA2ClearAudioBuffer()
{
	if (!pSourceVoice || FAILED(pSourceVoice->Stop(0)))
		return;
	// Do not reuse flushed slots until the stopped voice releases them.
	clearingBuffer = SUCCEEDED(pSourceVoice->FlushSourceBuffers());
	if (!clearingBuffer)
		pSourceVoice->Start(0);
}
