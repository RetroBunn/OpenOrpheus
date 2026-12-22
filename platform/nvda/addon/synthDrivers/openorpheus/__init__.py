# OpenOrpheus for NVDA: the speech synthesizer of Orpheus 3.06, decompiled
# (OpenOrpheus.dll, 32-bit beside this file and 64-bit in x64, with its languages
# and voices). It runs in NVDA 2019.3 and later.
#
# The engine runs on a thread of its own and hands its audio, a block at a
# time, to a callback (audio method 1). The callback only queues each block;
# a feeder thread of this driver plays them through NVDA's own player
# (nvwave), so that the engine's thread never waits on the audio device.
#
# NVDA's index commands, pauses and the end of each speech sequence travel
# with the text as index marks (parameter 14). The engine keeps only the last
# mark at any one position of the text, so the driver sends one mark of its
# own at each position that needs one, a token, and keeps what the token
# stands for: NVDA's indexes to report, a pause to play, the sequence's end.
# A sequence is over once its end mark has come and the engine no longer
# reports talking: the engine stops talking only after its last block has
# reached the callback. When the queue holds more than a little audio the
# callback refuses the block, and the engine keeps it and offers it again a
# tick later, so that it does not synthesize far ahead of what plays.
#
# NVDA's player cuts the silence at the start of speech (the trimLeadingSilence
# setting), so the first syllable can reach it as a sliver of a few ms, which
# plays out before the engine's next block comes, a tick later: a break in the
# first syllable. So at the start of speech the feeder holds the audio back
# until there is enough of it past the silence to cover that tick.

# NVDA ran on Python 3.7 until 2024.1, which cannot evaluate "int | None"
from __future__ import annotations

import ctypes
import math
import queue
import threading
from collections import OrderedDict
from locale import strxfrm

import buildVersion
import characterProcessing
import config
import languageHandler
import nvwave
from autoSettingsUtils.driverSetting import DriverSetting
from autoSettingsUtils.utils import StringParameterInfo
from logHandler import log
from speech.commands import (
	BreakCommand,
	CharacterModeCommand,
	IndexCommand,
	LangChangeCommand,
	PitchCommand,
	RateCommand,
	VolumeCommand,
)
from synthDriverHandler import SynthDriver as BaseSynthDriver
from synthDriverHandler import VoiceInfo, changeVoice, synthDoneSpeaking, synthIndexReached

from . import _orpheus

# Orpheus's languages (their numbers) as NVDA's language codes
LANGUAGE_CODES = {
	1: "en_US",
	30: "el",
	31: "nl",
	33: "fr",
	34: "es_ES",
	36: "hu",
	38: "hr",
	39: "it",
	40: "ro",
	42: "cs",
	44: "en_GB",
	45: "da",
	46: "sv",
	47: "nb_NO",
	48: "pl",
	49: "de",
	52: "es_419",
	55: "pt_BR",
	60: "ms",
	86: "zh_CN",
	91: "hi",
	351: "pt_PT",
	358: "fi",
	370: "lt",
	10044: "cy",
	10086: "zh_HK",
}

# The languages that have a relative here, which NVDA is asked to name with their
# country. (Not Castilian: its name with a country is "Spanish (Spain,
# International Sort)". As "Spanish" it stands beside "Spanish (Latin America)".)
NAMED_WITH_COUNTRY = {1, 44, 52, 55, 351}

# The languages the engine's own names say better: Windows has names for how
# Putonghua and Cantonese are written, not for how they are spoken.
NAMED_BY_ENGINE = {86, 10086}

# The language box's setting. NVDA looks its choices up as "available" and the id
# capitalized and in the plural (_get_availableOrpheuslanguages), so the id is one
# word in lower case; and not "language", as availableLanguages is another thing to
# NVDA, the set of codes the synthesizer speaks.
LANGUAGE_SETTING = "orpheuslanguage"

# A voice's flags (TTSGetVoices): the language's default voice
VOICE_DEFAULT = 0x1000

# The second half of a voice's uid says which voice it is, in every language: the
# first formant voice is 0x0200 (0 in Finnish), the second 0x2000, Orpheus 1's
# Mike 0x4007, the natural men 0x1000. A voice made in OpenOConfig is numbered from
# 0x8000 and is in one language only.
FIRST_VOICE = 0x0200
FIRST_OWN_VOICE = 0x8000

# The range of the engine's pitch base (parameter 1), which is NVDA's pitch
# setting's, 0 to 100, in even steps of ratio (2.3 % each).
MIN_PITCH_HZ = 50
MAX_PITCH_HZ = 500

# The range of the engine's speed (parameter 0), which is NVDA's rate setting's,
# 0 to 100, in even steps of ratio (4.7 % each): 50 is the engine's normal speed.
MIN_SPEED = 10
MAX_SPEED = 1000

# How far NVDA's pitch commands (its capital pitch change) move the pitch, in
# steps of the setting. NVDA's default, 30, is then 1.6 times the pitch; as whole
# steps it would be an octave.
PITCH_COMMAND_STEPS = 2 / 3

# Set in the driver's section of NVDA's configuration once the pitch saved there
# is on the scale above (SynthDriver.initSettings), and once the rate and the
# inflection saved there are
CONFIG_PITCH_SCALE = "pitchScale"
CONFIG_RATE_SCALE = "rateScale"
CONFIG_INFLECTION_SCALE = "inflectionScale"

# Index mark tokens: above NVDA's own indexes (1 to 9999)
FIRST_TOKEN = 0x10000
LAST_TOKEN = 0x7FFFFFFF

# What a token stands for
ACT_INDEX = 0  # report NVDA's index
ACT_PAUSE = 1  # play a pause, in ms
ACT_END = 2  # the end of a speech sequence

# Spelling (parameter 2): letters and digits one at a time
SPELL_CHARACTERS = 3

# The most audio the queue holds before the callback refuses a block, in ms
MAX_QUEUED_MS = 2000

# At the start of speech, the audio past the leading silence held back before
# any is played, in ms: more than the engine takes for its next block (a block
# is 1379 samples at most, about 60 ms at 22050 Hz, and the engine makes one a
# tick)
START_MS = 50

# How many languages on each side of the one in use, in the settings ring, have
# NVDA's symbols loaded ahead (_SymbolLoader)
SYMBOLS_AHEAD = 3

# What NVDA's player counts as silence when it trims (nvdaHelper's
# silenceDetect.h: the largest sample value over 2^10)
SILENCE = 32767 >> 10


def _makePlayer(rate: int):
	"""NVDA's player, on the output device NVDA speaks through. NVDA 2025.1 moved the
	device from the speech settings to the audio ones. Until then a player could play
	through waveOut, a chunk at a time, and had to be told to gather small chunks, as
	NVDA's own eSpeak driver told it, or there were gaps between them."""
	if (buildVersion.version_year, buildVersion.version_major) >= (2025, 1):
		options = {"outputDevice": config.conf["audio"]["outputDevice"]}
	else:
		options = {"outputDevice": config.conf["speech"]["outputDevice"], "buffered": True}
	return nvwave.WavePlayer(channels=1, samplesPerSec=rate, bitsPerSample=16, **options)


def _lowestSymbolLevel():
	"""The symbol level "none", a constant of the module's until NVDA 2022.1."""
	levels = getattr(characterProcessing, "SymbolLevel", None)
	return levels.NONE if levels else characterProcessing.SYMLVL_NONE


def _trimsSilence() -> bool:
	"""Whether NVDA's player cuts the silence at the start of speech."""
	try:
		return bool(config.conf["speech"]["trimLeadingSilence"])
	except KeyError:
		return True


def _firstAudible(pcm: bytes) -> int | None:
	"""The byte offset of the first sample NVDA's player would not trim as
	silence, or None when it is all silence."""
	samples = memoryview(pcm)[: len(pcm) & ~1].cast("h")
	for i, v in enumerate(samples):
		if v > SILENCE or v < -SILENCE:
			return i * 2
	return None


def _languageName(languageId: int, engineName: str) -> str:
	"""A language's name for the user: NVDA's, in NVDA's language, where it has a
	good one."""
	code = LANGUAGE_CODES.get(languageId)
	if code is None or languageId in NAMED_BY_ENGINE:
		return engineName
	if languageId not in NAMED_WITH_COUNTRY:
		code = code.split("_")[0]
	return languageHandler.getLanguageDescription(code) or engineName


def _englishDialect() -> str:
	"""Which English plain "en" is, as NVDA's own language is on English Windows, of any
	country: Windows's language where that is English, or else US English. (The best
	match alone would be UK English, which has the one default voice of the two, Carol.)"""
	code = languageHandler.getWindowsLanguage() or ""
	return code if code.startswith("en_") else "en_US"


def _languageSetting() -> DriverSetting:
	"""The language box, with NVDA's own translated label. It is not saved: the
	language is the voice's, which is."""
	nvdaSetting = BaseSynthDriver.LanguageSetting()
	return DriverSetting(
		LANGUAGE_SETTING,
		nvdaSetting.displayNameWithAccelerator,
		availableInSettingsRing=True,
		displayName=nvdaSetting.displayName,
		useConfig=False,
	)


def _openVoicePanels() -> list:
	"""NVDA's voice settings, where its settings dialog is open on them: a panel inside
	the dialog's speech panel, which is the one the dialog knows."""
	import wx
	from gui.settingsDialogs import MultiCategorySettingsDialog, SpeechSettingsPanel

	return [
		panel.voicePanel
		for window in wx.GetTopLevelWindows()
		if isinstance(window, MultiCategorySettingsDialog) and not window.IsBeingDeleted()
		for panel in window.catIdToInstanceMap.values()
		if isinstance(panel, SpeechSettingsPanel)
	]


def _pitchPosition(hz: float) -> int:
	"""NVDA's pitch setting nearest to a pitch in Hz."""
	hz = max(MIN_PITCH_HZ, min(MAX_PITCH_HZ, hz))
	return round(100 * math.log(hz / MIN_PITCH_HZ, MAX_PITCH_HZ / MIN_PITCH_HZ))


def _utf16Length(text: str) -> int:
	return len(text.encode("utf-16-le")) // 2


class _Voice:
	"""A voice of the engine: its language's place (parameter 12) and its own
	(parameter 7) among the installed ones."""

	def __init__(self, languageIndex: int, languageId: int, languageName: str, index: int, info):
		self.languageIndex = languageIndex
		self.languageId = languageId
		self.languageName = languageName
		self.index = index
		self.uid = info.uid
		self.name = info.name
		self.pitch = info.pitch
		self.pitchPosition = _pitchPosition(info.pitch)  # its own pitch on NVDA's setting
		self.prosodyScale = max(0, min(100, info.prosodyScale))  # its own inflection
		self.isDefault = bool(info.flags & VOICE_DEFAULT)
		self.id = "%08x" % info.uid
		kind = info.uid & 0xFFFF or FIRST_VOICE
		self.kind = kind if kind < FIRST_OWN_VOICE else None  # the same voice in every language
		self.code = LANGUAGE_CODES.get(languageId)


class _SymbolLoader:
	"""Loads NVDA's symbols (the names of its punctuation and emoji) for languages about
	to be used. NVDA loads a language's the first time it speaks in it, before it
	speaks, which takes 0.15 s, and keeps them: going through the languages in the
	settings ring stopped at each new one. They are 2 MB a language, so only the
	nearest languages' are loaded, on a thread of its own."""

	def __init__(self):
		self._done: set[str] = set()  # the thread's only
		self._wanted: queue.SimpleQueue = queue.SimpleQueue()
		self._thread = threading.Thread(target=self._run, name="OpenOrpheus symbols", daemon=True)
		self._thread.start()

	def want(self, codes: list[str]):
		"""These languages' next, the first first, instead of what was still to load."""
		self._wanted.put(codes)

	def stop(self):
		self._wanted.put(None)

	def _run(self):
		while True:
			codes = self._wanted.get()
			while codes is not None:
				try:
					codes = self._wanted.get_nowait()
					continue
				except queue.Empty:
					pass
				codes = [c for c in codes if c not in self._done]
				if not codes:
					break
				self._load(codes.pop(0))
			if codes is None:
				return

	def _load(self, code: str):
		self._done.add(code)
		try:
			# as speech does: with the voice's language only where NVDA goes by it
			if config.conf["speech"]["trustVoiceLanguage"]:
				characterProcessing.processSpeechSymbols(code, " ", _lowestSymbolLevel())
		except Exception:
			log.debugWarning(f"OpenOrpheus: no symbols loaded ahead for {code}", exc_info=True)


class SynthDriver(BaseSynthDriver):
	name = "openorpheus"
	# Translators: the synthesizer's name in NVDA's list
	description = "OpenOrpheus"

	supportedSettings = (
		_languageSetting(),
		BaseSynthDriver.VoiceSetting(),
		BaseSynthDriver.RateSetting(),
		BaseSynthDriver.PitchSetting(),
		BaseSynthDriver.InflectionSetting(),
		BaseSynthDriver.VolumeSetting(),
	)
	supportedCommands = {
		IndexCommand,
		BreakCommand,
		CharacterModeCommand,
		LangChangeCommand,
		PitchCommand,
		RateCommand,
		VolumeCommand,
	}
	supportedNotifications = {synthIndexReached, synthDoneSpeaking}

	@classmethod
	def check(cls):
		import os

		return os.path.isfile(_orpheus.dllPath())

	def __init__(self):
		super().__init__()
		self._lock = threading.Lock()
		# The callback's blocks: (generation, pcm bytes, [(byte offset, token)])
		self._blocks: queue.Queue = queue.Queue()
		self._generation = 0  # bumped by cancel: blocks of an older one are dropped
		self._muting = False  # set while cancel mutes the engine: the callback drops its blocks
		self._tokens: dict[int, list[tuple[int, int]]] = {}
		self._nextToken = FIRST_TOKEN
		self._sequences = 0  # sequences spoken whose end mark has not come
		self._ended = False  # an end mark came: look for the engine to stop talking
		self._channelVoice: _Voice | None = None  # the voice the channel was last given
		self._engine = _orpheus.Engine(self._onAudio)
		fmt = self._engine.waveFormat()
		self._player = _makePlayer(fmt.rate)
		self._bytesPerMs = fmt.rate * 2 / 1000
		self._queued = 0  # bytes in the queue, of the current generation
		self._maxQueued = int(MAX_QUEUED_MS * self._bytesPerMs)
		self._startBytes = int(START_MS * self._bytesPerMs) & ~1
		# the start of speech held back (feeder thread only): [(pcm, onDone)], the
		# generation it belongs to (None: the next audio starts a new stream), and
		# how many of its bytes are past the leading silence (-1: none yet)
		self._held: list = []
		self._heldGeneration: int | None = None
		self._heldAudible = -1
		self._holding = False
		self._voices = self._listVoices()
		self._voice = self._initialVoice()
		# the voice the user chose, which a change of language keeps (_voiceInLanguage)
		self._chosenVoice = self._voice
		self._rate = 50
		self._pitch = self._voice.pitchPosition
		self._inflection = self._voice.prosodyScale
		self._volume = 100
		self._symbols = _SymbolLoader()
		self._loadSymbolsAhead()
		self._running = True
		self._feeder = threading.Thread(target=self._feed, name="OpenOrpheus feeder", daemon=True)
		self._feeder.start()

	# ---- voices ----

	def _listVoices(self) -> "OrderedDict[str, _Voice]":
		voices = OrderedDict()
		for languageIndex, (languageId, languageName) in enumerate(self._engine.languages()):
			for index, info in enumerate(self._engine.voices(languageId)):
				v = _Voice(languageIndex, languageId, languageName, index, info)
				voices[v.id] = v
		if not voices:
			raise RuntimeError("OpenOrpheus has no voices")
		return voices

	def _languageVoice(self, code: str | None) -> _Voice | None:
		"""The voice for a language: the default one of the language that matches it
		best, or None when no installed language does."""
		if not code:
			return None
		code = languageHandler.normalizeLanguage(code)
		if not code:
			return None
		if code == "en":
			code = _englishDialect()
		root = code.split("_")[0]
		for exact in (True, False):
			chosen = None
			for v in self._voices.values():
				if not v.code:
					continue
				vc = languageHandler.normalizeLanguage(v.code)
				if (vc == code) if exact else (vc.split("_")[0] == root):
					if chosen is None or (v.isDefault and not chosen.isDefault):
						chosen = v
			if chosen:
				return chosen
		return None

	def _voiceInLanguage(self, languageId: int) -> _Voice:
		"""The user's voice in a language: the one chosen, if that is its language, or
		else the same voice there (Synthetic Andy in English is Pierre in French), or the
		language's default where it has none (Brad in Greek)."""
		chosen = self._chosenVoice
		if chosen.languageId == languageId:
			return chosen
		voices = [v for v in self._voices.values() if v.languageId == languageId]
		same = (v for v in voices if v.kind is not None and v.kind == chosen.kind)
		return next(same, None) or next((v for v in voices if v.isDefault), voices[0])

	def _loadSymbolsAhead(self):
		"""Has the symbols of the languages next to this one in the settings ring
		loaded, the nearest first, the next one before the one before."""
		codes = {str(v.languageId): v.code for v in self._voices.values()}
		ring = list(self._get_availableOrpheuslanguages())
		at = ring.index(str(self._voice.languageId))
		near = [at + d for n in range(1, SYMBOLS_AHEAD + 1) for d in (n, -n)]
		found = (codes[ring[i]] for i in near if 0 <= i < len(ring))
		normalized = (languageHandler.normalizeLanguage(c) for c in found if c)
		self._symbols.want([c for c in normalized if c])

	def _initialVoice(self) -> _Voice:
		v = self._languageVoice(languageHandler.getLanguage())
		if v is None:
			v = self._languageVoice("en_US")
		return v or next(iter(self._voices.values()))

	def _get_availableVoices(self):
		# The voice box has the voices of the language in the language box, which says the
		# language: here they have their names only. (NVDA names a voice's dictionary file
		# after its name here, so voices of one name in several languages share one.)
		return OrderedDict(
			(v.id, VoiceInfo(v.id, v.name, v.code))
			for v in self._voices.values()
			if v.languageId == self._voice.languageId
		)

	def _get_availableLanguages(self) -> set[str | None]:
		return {v.code for v in self._voices.values()}

	def _get_availableOrpheuslanguages(self):
		names = {v.languageId: _languageName(v.languageId, v.languageName) for v in self._voices.values()}
		return OrderedDict(
			(str(i), StringParameterInfo(str(i), name))
			for i, name in sorted(names.items(), key=lambda item: strxfrm(item[1]))
		)

	def _get_orpheuslanguage(self) -> str:
		return str(self._voice.languageId)

	def _set_orpheuslanguage(self, value: str):
		"""Goes to the user's voice in the language (_voiceInLanguage)."""
		if value == self._get_orpheuslanguage():
			return
		languageId = next((v.languageId for v in self._voices.values() if str(v.languageId) == value), None)
		if languageId is None:
			raise ValueError(f"no such language: {value}")
		chosen = self._chosenVoice
		# as NVDA changes a voice: with its dictionary, and the settings ring made again
		changeVoice(self, self._voiceInLanguage(languageId).id)
		# still the voice chosen: from a language without it, the next one has it again
		self._chosenVoice = chosen
		panels = _openVoicePanels()
		for panel in panels:
			# NVDA fills the voice box only when it makes it, and reads the choice from _voices
			panel._voices = list(self.availableVoices.values())
			panel.voiceList.SetItems([v.displayName for v in panel._voices])
			panel.updateDriverSettings(changedSetting=LANGUAGE_SETTING)
		if not panels:
			# From the settings ring, where NVDA saves the settings after a change of voice.
			# The dialog saves them, or not, when it is closed.
			self.saveSettings()

	def _get_voice(self) -> str:
		return self._voice.id

	def _set_voice(self, value: str):
		v = self._voices.get((value or "").lower())
		if v is None:
			raise ValueError(f"no such voice: {value}")
		if v is not self._voice:
			# The pitch and the inflection go to the new voice's own. NVDA then shows them,
			# and when it is loading its configuration sets those saved there.
			self._pitch = v.pitchPosition
			self._inflection = v.prosodyScale
			self._chosenVoice = v
		newLanguage = v.languageId != self._voice.languageId
		self._voice = v
		if newLanguage:
			self._loadSymbolsAhead()

	def _get_language(self) -> str | None:
		return self._voice.code

	# ---- the settings, as the engine's parameters ----

	def initSettings(self):
		# The pitch setting once had each voice's own pitch at 50, from 60 % of it at 0
		# to twice it at 100. A pitch saved then is put where it sounds the same.
		# The rate setting once went from a quarter of the normal speed at 0 to it at
		# 50 (and on to ten times it at 100, as now). A rate below 50 saved then is put
		# where it sounds the same.
		# The inflection setting once had each voice's own inflection at 50. One saved
		# then is put where it sounds the same.
		conf = config.conf["speech"]
		old = conf.isSet(self.name) and not conf[self.name].isSet(CONFIG_PITCH_SCALE)
		oldRate = conf.isSet(self.name) and not conf[self.name].isSet(CONFIG_RATE_SCALE)
		oldInflection = conf.isSet(self.name) and not conf[self.name].isSet(CONFIG_INFLECTION_SCALE)
		super().initSettings()
		conf = conf[self.name]
		if old:
			p, own = self._pitch, self._voice.pitch
			self._pitch = _pitchPosition(own * (0.6 + 0.4 * p / 50 if p <= 50 else p / 50))
			conf["pitch"] = self._pitch
		conf[CONFIG_PITCH_SCALE] = "hz"
		if oldRate and self._rate < 50:
			self._rate = round(50 + (self._rate - 50) * math.log10(4))
			conf["rate"] = self._rate
		conf[CONFIG_RATE_SCALE] = "full"
		if oldInflection:
			i, own = self._inflection, self._voice.prosodyScale
			self._inflection = round(own * i / 50 if i <= 50 else own + (100 - own) * (i - 50) / 50)
			conf["inflection"] = self._inflection
		conf[CONFIG_INFLECTION_SCALE] = "full"

	def loadSettings(self, onlyChanged: bool = False):
		if buildVersion.version_year < 2023:
			# Until 2023.1 NVDA loaded every setting, those it does not save too: an error
			# with no language there, and its settings ring leaves the last one chosen in it,
			# which may not be the voice's. So it is given the saved voice's.
			conf = config.conf["speech"][self.name]
			voice = self._voices.get((conf.get("voice") or "").lower(), self._voice)
			if conf.get(LANGUAGE_SETTING) != str(voice.languageId):
				conf[LANGUAGE_SETTING] = str(voice.languageId)
		super().loadSettings(onlyChanged)

	def _get_rate(self) -> int:
		return self._rate

	def _set_rate(self, value: int):
		self._rate = max(0, min(100, int(value)))

	def _get_pitch(self) -> int:
		return self._pitch

	def _set_pitch(self, value: int):
		self._pitch = max(0, min(100, int(value)))

	def _get_inflection(self) -> int:
		return self._inflection

	def _set_inflection(self, value: int):
		self._inflection = max(0, min(100, int(value)))

	def _get_volume(self) -> int:
		return self._volume

	def _set_volume(self, value: int):
		self._volume = max(0, min(100, int(value)))

	@staticmethod
	def _speed(rate: int) -> int:
		"""NVDA's rate as the engine's speed: 0 to 100 is all of the engine's range,
		10 to 1000, in even steps of ratio, so that 50 is its normal speed (100)."""
		r = max(0, min(100, rate))
		return round(MIN_SPEED * (MAX_SPEED / MIN_SPEED) ** (r / 100))

	@staticmethod
	def _pitchHz(pitch: float, voice: _Voice) -> int:
		"""NVDA's pitch as the engine's pitch base: 0 to 100 is all of the engine's
		range. Where the voice's own pitch is nearest, it is exactly that."""
		p = max(0, min(100, pitch))
		if p == voice.pitchPosition:
			return max(MIN_PITCH_HZ, min(MAX_PITCH_HZ, voice.pitch))
		return round(MIN_PITCH_HZ * (MAX_PITCH_HZ / MIN_PITCH_HZ) ** (p / 100))

	# ---- speaking ----

	def _newToken(self, actions: list[tuple[int, int]]) -> int:
		t = self._nextToken
		self._nextToken = FIRST_TOKEN if t >= LAST_TOKEN else t + 1
		self._tokens[t] = actions
		return t

	def speak(self, speechSequence):
		text: list[str] = []
		pos = 0
		params: list[tuple[int, int, int]] = []
		actions: list[tuple[int, int]] = []  # waiting for the next position's token
		voice = self._voice
		pitchChange = 0.0  # NVDA's pitch command in force, in steps of the setting

		def flushActions():
			if actions:
				params.append((pos, _orpheus.P_MARK, self._newToken(list(actions))))
				actions.clear()

		def pitchHz(v: _Voice) -> int:
			# another language's voice is as far from its own pitch as the user's voice is
			return self._pitchHz(v.pitchPosition + self._pitch - self._voice.pitchPosition + pitchChange, v)

		def prosodyScale(v: _Voice) -> int:
			# NVDA's inflection is the engine's prosody scale, 0 to 100; another
			# language's voice is as far from its own as the user's voice is, but level
			# where that is
			if v is self._voice or self._inflection == 0:
				return self._inflection
			return max(0, min(100, v.prosodyScale + self._inflection - self._voice.prosodyScale))

		def setVoice(v: _Voice):
			if self._channelVoice is not v:
				params.append((pos, _orpheus.P_LANGUAGE, v.languageIndex))
				params.append((pos, _orpheus.P_VOICE, v.index))
				self._channelVoice = v
			# a voice change sets the pitch to the voice's own: set them again
			params.append((pos, _orpheus.P_PITCH, pitchHz(v)))
			params.append((pos, _orpheus.P_PROSODY_SCALE, prosodyScale(v)))

		with self._lock:
			setVoice(voice)
			params.append((0, _orpheus.P_SPEED, self._speed(self._rate)))
			params.append((0, _orpheus.P_VOLUME, self._volume))
			params.append((0, _orpheus.P_SPELLING, 0))
			for item in speechSequence:
				if isinstance(item, str):
					t = item.replace("\0", " ")
					if not t:
						continue
					flushActions()
					text.append(t)
					pos += _utf16Length(t)
				elif isinstance(item, IndexCommand):
					actions.append((ACT_INDEX, item.index))
				elif isinstance(item, BreakCommand):
					if item.time > 0:
						actions.append((ACT_PAUSE, min(item.time, 60000)))
				elif isinstance(item, CharacterModeCommand):
					params.append((pos, _orpheus.P_SPELLING, SPELL_CHARACTERS if item.state else 0))
				elif isinstance(item, PitchCommand):
					# the offset and not the new value, which is from the pitch last saved:
					# in NVDA's settings dialog that is not yet the one in use
					pitchChange = item.offset * PITCH_COMMAND_STEPS
					params.append((pos, _orpheus.P_PITCH, pitchHz(voice)))
				elif isinstance(item, RateCommand):
					params.append((pos, _orpheus.P_SPEED, self._speed(item.newValue)))
				elif isinstance(item, VolumeCommand):
					params.append((pos, _orpheus.P_VOLUME, max(0, min(100, item.newValue))))
				elif isinstance(item, LangChangeCommand):
					v = self._languageVoice(item.lang) if item.lang else None
					if v is None or v.languageId == self._voice.languageId:
						v = self._voice  # the user's voice: no other installed language fits
					else:
						v = self._voiceInLanguage(v.languageId)
					if v is not voice:
						voice = v
						setVoice(v)
				else:
					log.debugWarning(f"OpenOrpheus: unsupported speech item {item!r}")
			actions.append((ACT_END, 0))
			tokensBefore = set(self._tokens)
			flushActions()
			ours = set(self._tokens) - tokensBefore
			self._sequences += 1
		joined = "".join(text)
		# 15: the engine's thread held the channel for longer than the call waits (50 ms)
		for attempt in range(20):
			r = self._engine.append(joined, params)
			if r != _orpheus.ERR_BUSY:
				break
		if r == 0:
			for attempt in range(20):
				r = self._engine.speakAppended()
				if r != _orpheus.ERR_BUSY:
					break
		if r:
			log.error(f"OpenOrpheus: the engine refused speech (error {r})")
			with self._lock:
				for t in ours:
					self._tokens.pop(t, None)
				self._sequences = max(0, self._sequences - 1)
				idle = self._sequences == 0 and not self._ended
			if idle:
				synthDoneSpeaking.notify(synth=self)

	def cancel(self):
		with self._lock:
			self._muting = True
			self._generation += 1
			self._tokens.clear()
			self._queued = 0
			self._sequences = 0
			self._ended = False
			# after a mute, which parameters the channel kept is not known
			self._channelVoice = None
		self._player.stop()
		self._engine.mute()
		with self._lock:
			self._muting = False

	def pause(self, switch: bool):
		self._player.pause(switch)

	# ---- the engine's thread ----

	def _onAudio(self, channel, pcm, samples, marks, nmarks):
		try:
			with self._lock:
				if self._muting or not self._running:
					return 0
				if self._queued > self._maxQueued:
					return 1  # kept by the engine, offered again a tick later
				generation = self._generation
				self._queued += samples * 2
			data = ctypes.string_at(pcm, samples * 2) if samples else b""
			tokens = [
				(max(0, min(samples, marks[i].pos)) * 2, marks[i].value & 0xFFFFFFFF)
				for i in range(nmarks)
				if marks[i].type == _orpheus.MARK_INDEX
			]
			self._blocks.put((generation, data, tokens))
		except Exception:
			log.error("OpenOrpheus: audio callback", exc_info=True)
		return 0

	# ---- the feeder thread ----

	def _feed(self):
		while True:
			try:
				item = self._blocks.get(timeout=0.01 if self._ended else None)
			except queue.Empty:
				item = None
			if item is not None:
				if item[0] is None:
					return
				item, last = self._gather(item)
				self._play(*item)
				if last:
					return
			if self._ended:
				self._checkDone()

	def _gather(self, item):
		"""The block taken, with the blocks of its generation queued after it, as one:
		fed together, the player's C code keeps its device supplied while this
		thread waits outside Python's lock, which NVDA's own work may hold for a
		while. Also whether the end of the thread came with them."""
		generation, data, tokens = item
		parts = [data]
		size = len(data)
		tokens = list(tokens)
		last = False
		while True:
			try:
				nxt = self._blocks.get_nowait()
			except queue.Empty:
				break
			if nxt[0] is None:
				last = True
				break
			if nxt[0] != generation:
				# blocks of another generation: play what was gathered, then these
				self._release_queued(generation, size)
				self._play(generation, b"".join(parts), tokens)
				generation, parts, size, tokens = nxt[0], [], 0, []
			tokens.extend((offset + size, token) for offset, token in nxt[2])
			parts.append(nxt[1])
			size += len(nxt[1])
		self._release_queued(generation, size)
		return (generation, b"".join(parts), tokens), last

	def _release_queued(self, generation: int, size: int):
		with self._lock:
			if generation == self._generation:
				self._queued -= size

	def _stale(self, generation: int) -> bool:
		return generation != self._generation

	def _play(self, generation: int, data: bytes, tokens: list[tuple[int, int]]):
		if self._stale(generation):
			return
		prev = 0
		for offset, token in tokens:
			with self._lock:
				acts = self._tokens.pop(token, None) if not self._stale(generation) else None
			if acts is None:
				continue
			for act, value in acts:
				if act == ACT_INDEX:
					self._feedChunk(generation, data[prev:offset], lambda i=value: self._indexReached(i))
					prev = offset
				elif act == ACT_PAUSE:
					self._feedChunk(generation, data[prev:offset])
					prev = offset
					n = int(value * self._bytesPerMs) & ~1
					self._feedChunk(generation, bytes(n))
				elif act == ACT_END:
					with self._lock:
						if not self._stale(generation):
							self._sequences -= 1
							if self._sequences <= 0:
								self._sequences = 0
								self._ended = True
		self._feedChunk(generation, data[prev:])

	def _feedChunk(self, generation: int, chunk: bytes, onDone=None):
		if self._stale(generation) or (not chunk and onDone is None):
			return
		if self._heldGeneration != generation:
			# a new stream: after a cancel, or after the player went idle
			self._heldGeneration = generation
			self._held = []
			self._heldAudible = -1
			self._holding = _trimsSilence()
		if self._holding:
			self._held.append((chunk, onDone))
			if self._heldAudible < 0:
				first = _firstAudible(chunk)
				if first is not None:
					self._heldAudible = len(chunk) - first
			else:
				self._heldAudible += len(chunk)
			if self._heldAudible >= self._startBytes:
				self._release(generation)
			return
		self._feedNow(generation, chunk, onDone)

	def _release(self, generation: int):
		"""Feed what the start of speech held back."""
		held, self._held = self._held, []
		self._holding = False
		for chunk, onDone in held:
			self._feedNow(generation, chunk, onDone)

	def _feedNow(self, generation: int, chunk: bytes, onDone=None):
		if self._stale(generation):
			return
		self._player.feed(chunk, onDone=onDone)
		# cancelled while feeding: what was fed may have gone in after the player stopped
		if self._stale(generation):
			self._player.stop()

	def _indexReached(self, index: int):
		synthIndexReached.notify(synth=self, index=index)

	def _checkDone(self):
		"""The sequences are over when the engine no longer talks: every block it
		made has then reached the callback, and so the queue."""
		with self._lock:
			generation = self._generation
			if not self._ended or self._sequences:
				return
		talking = self._engine.talking()
		if talking is None or talking:
			return
		if not self._blocks.empty():
			return  # its last blocks are still to be played: then check again
		with self._lock:
			if self._stale(generation) or self._sequences:
				return
			self._ended = False
		# speech too short to fill the hold: play what there is
		if self._heldGeneration == generation:
			self._release(generation)
		self._heldGeneration = None  # the player trims again after idle
		self._player.idle()
		if not self._stale(generation):
			synthDoneSpeaking.notify(synth=self)

	def terminate(self):
		self.cancel()
		with self._lock:
			self._running = False
		self._symbols.stop()
		self._blocks.put((None, b"", []))
		self._feeder.join(5)
		self._engine.close()
		self._player.close()
		super().terminate()
