# OpenOrpheus for NVDA: the engine's API, through ctypes, from
# OpenOrpheus.dll: the 32-bit one beside this file, or in 64-bit NVDA (2026.1 and
# later) the one in x64, which reads the same voices. The functions and records are the
# original Orpheus 3.06's (docs/api.md in the OpenOrpheus repository); on x64
# the records are naturally aligned.

from __future__ import annotations  # for NVDA's Python 3.7, until 2024.1

import ctypes
import os
from ctypes import POINTER, Structure, byref, c_int16, c_int32, c_uint16, c_uint32, c_void_p, c_wchar

DLL_NAME = "OpenOrpheus.dll"
FOLDER = os.path.dirname(os.path.abspath(__file__))

# Parameter numbers (docs/api.md)
P_SPEED = 0
P_PITCH = 1
P_SPELLING = 2
P_VOICE = 7
P_VOLUME = 8
P_LANGUAGE = 12
P_MARK = 14
P_PROSODY_SCALE = 17

# Audio methods
METHOD_CALLBACK = 1

# Mark types in the callback
MARK_INDEX = 2

# Errors (TTS_xxx)
ERR_BUSY = 15  # the channel's lock was held for longer than the call waits


class TTSPARAM(Structure):
	_fields_ = [
		("textIndex", c_uint32),
		("phonIndex", c_uint32),
		("param", c_uint32),
		("value", c_int32),
	]


class AUCTL(Structure):
	_fields_ = [("pos", c_int32), ("type", c_int32), ("value", c_int32)]


class LANGINFO(Structure):
	"""TTSGetLangs's record: 140 bytes."""

	_pack_ = 1
	_fields_ = [("id", c_int32), ("name", c_wchar * 64), ("version", c_uint16 * 4)]


class VOICEINFO(Structure):
	"""TTSGetVoices's record: 148 bytes."""

	_pack_ = 1
	_fields_ = [
		("name", c_wchar * 64),
		("pitch", c_int32),
		("prosodyScale", c_int32),
		("gender", c_int16),
		("age", c_int16),
		("flags", c_uint32),
		("uid", c_uint32),
	]


class WAVEFORMAT(Structure):
	_fields_ = [
		("tag", c_uint16),
		("channels", c_uint16),
		("rate", c_uint32),
		("bytesPerSec", c_uint32),
		("align", c_uint16),
		("bits", c_uint16),
		("extra", c_uint16),
		("unused", c_uint16),
	]


# DWORD fn(DWORD channel, short *pcm, DWORD samples, AUCTL *marks, DWORD nmarks):
# 0 when the buffer was taken
AUDIO_CALLBACK = ctypes.WINFUNCTYPE(c_uint32, c_uint32, POINTER(c_int16), c_uint32, POINTER(AUCTL), c_uint32)


class OrpheusError(OSError):
	def __init__(self, function: str, code: int):
		super().__init__(f"{function} failed with Orpheus error {code}")
		self.code = code


def is64BitProcess() -> bool:
	return ctypes.sizeof(c_void_p) == 8


def dllPath() -> str:
	return os.path.join(FOLDER, "x64", DLL_NAME) if is64BitProcess() else os.path.join(FOLDER, DLL_NAME)


class Engine:
	"""OpenOrpheus.dll and one channel of it."""

	def __init__(self, callback):
		self._dll = ctypes.WinDLL(dllPath())
		d = self._dll
		for name, args in (
			("TTSOpen", (POINTER(c_uint32), c_int32, AUDIO_CALLBACK)),
			("TTSClose", (c_uint32,)),
			("TTSCloseDown", ()),
			("TTSMute", (c_uint32,)),
			("TTSAppend", (c_uint32, c_uint32, POINTER(TTSPARAM), c_uint32, ctypes.c_void_p)),
			("TTSSpeakAppend", (c_uint32,)),
			("TTSReadStatus", (c_uint32, POINTER(c_int32))),
			("TTSGetWaveFormat", (c_uint32, POINTER(WAVEFORMAT))),
			("TTSGetLangs", (POINTER(c_int32), POINTER(POINTER(LANGINFO)))),
			("TTSGetVoices", (c_uint32, c_int32, POINTER(c_int32), POINTER(POINTER(VOICEINFO)))),
		):
			f = getattr(d, name)
			f.argtypes = args
			f.restype = c_int32
		# kept alive as long as the channel: the engine calls it on its own thread
		self._callback = AUDIO_CALLBACK(callback)
		self.channel = c_uint32(0)
		self._check("TTSOpen", d.TTSOpen(byref(self.channel), METHOD_CALLBACK, self._callback))

	@staticmethod
	def _check(name: str, r: int):
		if r:
			raise OrpheusError(name, r)

	def close(self):
		if self._dll is None:
			return
		self._dll.TTSClose(self.channel)
		self._dll.TTSCloseDown()
		self._dll = None

	def waveFormat(self) -> WAVEFORMAT:
		fmt = WAVEFORMAT()
		self._check("TTSGetWaveFormat", self._dll.TTSGetWaveFormat(self.channel, byref(fmt)))
		return fmt

	def languages(self) -> list[tuple[int, str]]:
		"""The installed languages, in the order parameter 12 counts them: (number, name)."""
		n = c_int32(0)
		recs = POINTER(LANGINFO)()
		self._check("TTSGetLangs", self._dll.TTSGetLangs(byref(n), byref(recs)))
		return [(recs[i].id, recs[i].name) for i in range(n.value)]

	def voices(self, language: int) -> list[VOICEINFO]:
		"""A language's voices, in the order parameter 7 counts them."""
		n = c_int32(0)
		recs = POINTER(VOICEINFO)()
		self._check("TTSGetVoices", self._dll.TTSGetVoices(self.channel, language, byref(n), byref(recs)))
		out = []
		for i in range(n.value):
			v = VOICEINFO()
			ctypes.memmove(byref(v), byref(recs[i]), ctypes.sizeof(VOICEINFO))
			out.append(v)
		return out

	def append(self, text: str, params: list[tuple[int, int, int]]) -> int:
		"""The text and its parameter changes, (position in UTF-16 units, number, value),
		added to the channel's input; 0, or the engine's error."""
		raw = text.encode("utf-16-le")
		arr = (TTSPARAM * max(1, len(params)))()
		for i, (pos, num, value) in enumerate(params):
			arr[i].textIndex = pos
			arr[i].param = num
			arr[i].value = value
		buf = ctypes.create_string_buffer(raw, len(raw) + 2)
		return self._dll.TTSAppend(self.channel, len(params), arr, len(raw) // 2, buf)

	def speakAppended(self) -> int:
		return self._dll.TTSSpeakAppend(self.channel)

	def mute(self):
		self._dll.TTSMute(self.channel)

	def talking(self) -> bool | None:
		"""Whether the channel is talking; None when the engine was busy."""
		status = (c_int32 * 2)()
		r = self._dll.TTSReadStatus(self.channel, status)
		if r == ERR_BUSY:
			return None
		self._check("TTSReadStatus", r)
		return bool(status[0])
