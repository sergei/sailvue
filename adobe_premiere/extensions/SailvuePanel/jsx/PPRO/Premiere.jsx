// noinspection ES6ConvertVarToLetConst

/*************************************************************************
* ADOBE CONFIDENTIAL
* ___________________
*
* Copyright 2020 Adobe
* All Rights Reserved.
*
* NOTICE: Adobe permits you to use, modify, and distribute this file in
* accordance with the terms of the Adobe license agreement accompanying
* it. If you have received this file from a source other than Adobe,
* then your use, modification, or distribution of it requires the prior
* written permission of Adobe.
**************************************************************************/

// time display types

var TIMEDISPLAY_24Timecode				= 100;
var TIMEDISPLAY_25Timecode				= 101;
var TIMEDISPLAY_2997DropTimecode		= 102;
var TIMEDISPLAY_2997NonDropTimecode		= 103;
var TIMEDISPLAY_30Timecode				= 104;
var TIMEDISPLAY_50Timecode				= 105;
var TIMEDISPLAY_5994DropTimecode		= 106;
var TIMEDISPLAY_5994NonDropTimecode		= 107;
var TIMEDISPLAY_60Timecode				= 108;
var TIMEDISPLAY_Frames					= 109;
var TIMEDISPLAY_23976Timecode			= 110;
var TIMEDISPLAY_16mmFeetFrames			= 111;
var TIMEDISPLAY_35mmFeetFrames			= 112;
var TIMEDISPLAY_48Timecode				= 113;
var TIMEDISPLAY_AudioSamplesTimecode	= 200;
var TIMEDISPLAY_AudioMsTimecode			= 201;

var KF_Interp_Mode_Linear				= 0;
var KF_Interp_Mode_Hold					= 4;
var KF_Interp_Mode_Bezier				= 5;
var KF_Interp_Mode_Time					= 6;

// field type constants

var FIELDTYPE_Progressive	= 0;
var FIELDTYPE_UpperFirst	= 1;
var FIELDTYPE_LowerFirst	= 2;

// audio channel types

var AUDIOCHANNELTYPE_Mono			= 0;
var AUDIOCHANNELTYPE_Stereo			= 1;
var AUDIOCHANNELTYPE_51				= 2;
var AUDIOCHANNELTYPE_Multichannel	= 3;
var AUDIOCHANNELTYPE_4Channel		= 4;
var AUDIOCHANNELTYPE_8Channel		= 5;

// vr projection type

var VRPROJECTIONTYPE_None				= 0;
var VRPROJECTIONTYPE_Equirectangular	= 1;

// vr stereoscopic type

var VRSTEREOSCOPICTYPE_Monoscopic		= 0;
var VRSTEREOSCOPICTYPE_OverUnder		= 1;
var VRSTEREOSCOPICTYPE_SideBySide		= 2;

// constants used when clearing cache

var MediaType_VIDEO		= "228CDA18-3625-4d2d-951E-348879E4ED93"; // Magical constants from Premiere Pro's internal automation.
var MediaType_AUDIO		= "80B8E3D5-6DCA-4195-AEFB-CB5F407AB009";
var MediaType_ANY		= "FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF";

var MediaType_Audio = 0;	// Constants for working with setting value.
var MediaType_Video = 1;

var Colorspace_601 		= 0;
var Colorspace_709 		= 1;
var Colorspace_2020		= 2;
var Colorspace_2100HLG	= 3;

var BitPrecision_8bit	= 0;
var BitPrecision_10bit	= 1;
var BitPrecision_Float	= 2;
var BitPrecision_HDR	= 3;

var NOT_SET = "-400000";

function makeUUid() {
	return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, function(c) {
		var r = Math.random()*16|0, v = c == 'x' ? r : (r&0x3|0x8);
		return v.toString(16);
	});
}

 function isInArray(value, array) {
	for( var i = 0; i < array.length; i++) {
		if(array[i] === value) {
			return true;
		}
	}
	return false;
}

// True if bin is 60-VOICEOVER or any of its child bins
function isInVoiceOverBin(bin) {
	if (bin.name === "60-VOICEOVER") {
		return true;
	}
	var parts = bin.treePath ? bin.treePath.split(/[\\\/]/) : [];
	// parts[0] is empty, parts[1] is the project file; bins follow
	for (var i = 2; i < parts.length; i++) {
		if (parts[i] === "60-VOICEOVER") {
			return true;
		}
	}
	return false;
}

$._PPP_={
	getOrCreateBinByPath : function(pathStr) {
		if (!app || !app.project || !app.project.rootItem) {
			$._PPP_.updateEventPanel('No project is open.');
			return null;
		}
		var root = app.project.rootItem;
		var parts = pathStr.split('/');
		var current = root;
		for (var i = 0; i < parts.length; i++) {
			var part = parts[i];
			if (!part || part === '.') continue;
			var found = null;
			for (var c = 0; c < current.children.numItems; c++) {
				var child = current.children[c];
				if (child && child.name === part && child.type === ProjectItemType.BIN) {
					found = child;
					break;
				}
			}
			if (!found) {
				current.createBin(part);
				// find it again
				for (var c2 = 0; c2 < current.children.numItems; c2++) {
					var child2 = current.children[c2];
					if (child2 && child2.name === part && child2.type === ProjectItemType.BIN) {
						found = child2;
						break;
					}
				}
			}
			if (!found) {
				$._PPP_.updateEventPanel('Failed to create/find bin: ' + part);
				return null;
			}
			current = found;
		}
		return current;
	},

	getOrImportItem : function (filePath, destBin) {
		if (!destBin) { return null; }
		var f = new File(filePath);
		function find() {
			for (var i = 0; i < destBin.children.numItems; i++) {
				var child = destBin.children[i];
				if (child && typeof child.getMediaPath === 'function' && child.getMediaPath() === f.fsName) {
					return child;
				}
			}
			return null;
		}
		var item = find();
		if (item) { return item; }
		app.project.importFiles([f.fsName], true, destBin, false);
		return find();
	},

	findVideoTrackByName : function (seq, name) {
		for (var i = 0; i < seq.videoTracks.numTracks; i++) {
			if (seq.videoTracks[i].name === name) { return seq.videoTracks[i]; }
		}
		return null;
	},

	findRootBin : function (name) {
		var root = app.project.rootItem;
		for (var i = 0; i < root.children.numItems; i++) {
			var c = root.children[i];
			if (c && c.type === ProjectItemType.BIN && c.name === name) { return c; }
		}
		return null;
	},

	findTrackItem : function (track, projectItem, startSec) {
		for (var i = 0; i < track.clips.numItems; i++) {
			var ti = track.clips[i];
			if (ti.projectItem && ti.projectItem.nodeId === projectItem.nodeId && Math.abs(ti.start.seconds - startSec) < 0.01) {
				return ti;
			}
		}
		return null;
	},

	REFRAME_V2_MATCH_NAME : 'AE.ADBE Insta360 Reframe V2',
	REFRAME_V2_EFFECT_NAME : 'Insta360 Reframe V2',
	REFRAME_V2_PROPS : [
		[0, 'Resolution', 1],
		[1, 'Custom', [0, 0]],
		[2, 'Projection', 0],
		[3, 'Preset', 2],
		[4, 'Preset', 1],
		[5, 'View Control', 51.8218650817871],
		[6, 'Pan', 180],
		[7, 'Tilt', 0],
		[8, 'Roll', 0],
		[9, 'FOV Control', 100],
		[10, 'Distortion Control', 0.40000000596046],
		[11, 'Helps', false],
		[12, null, false]   // "Version V2.x.y" checkbox; name contains the plugin version
	],

	applyReframe : function (trackIndex, trackItem) {
		var qeSeq = qe.project.getActiveSequence();
		var qeTrack = qeSeq.getVideoTrackAt(trackIndex);
		var qeItem = null;
		for (var i = 0; i < qeTrack.numItems; i++) {
			var it = qeTrack.getItemAt(i);
			if (it && it.type !== 'Empty' && it.name === trackItem.name && Math.abs(Number(it.start.secs) - trackItem.start.seconds) < 0.05) {
				qeItem = it; break;
			}
		}
		if (!qeItem) { throw new Error('QE item not found for ' + trackItem.name); }
		qeItem.addVideoEffect(qe.project.getVideoEffectByName($._PPP_.REFRAME_V2_EFFECT_NAME));

		var comp = null;
		for (var c = 0; c < trackItem.components.numItems; c++) {
			if (trackItem.components[c].matchName === $._PPP_.REFRAME_V2_MATCH_NAME) { comp = trackItem.components[c]; }
		}
		if (!comp) { throw new Error('Reframe effect was not added to ' + trackItem.name); }

		var props = $._PPP_.REFRAME_V2_PROPS;
		if (comp.properties.numItems !== props.length) {
			throw new Error('Insta360 Reframe V2 has ' + comp.properties.numItems + ' properties, expected ' + props.length + '. Plugin version changed?');
		}
		for (var p = 0; p < props.length; p++) {
			var prop = comp.properties[props[p][0]];
			if (props[p][1] !== null && prop.displayName !== props[p][1]) {
				throw new Error('Reframe property ' + props[p][0] + ' is "' + prop.displayName + '", expected "' + props[p][1] + '". Plugin version changed?');
			}
			prop.setValue(props[p][2], true);
		}
	},

	setChapterMarkers : function (projectItem, markers) {
		var pm = projectItem.getMarkers();
		var old = [];
		for (var i = 0; i < pm.numMarkers; i++) {
			if (pm[i].type === 'Segmentation') { old.push(pm[i]); }
		}
		for (i = 0; i < old.length; i++) { pm.deleteMarker(old[i]); }

		for (i = 0; i < markers.length; i++) {
			var m = markers[i];
			var inSec = m.inMs / 1000.0;
			var nm = pm.createMarker(inSec);
			nm.name = m.name;
			nm.end = inSec + (m.outMs - m.inMs) / 1000.0;
			nm.comments = m.type + ',' + m.uuid + ',' + m.chapterClipFileName;
			nm.setTypeAsSegmentation();
			nm.setColorByIndex(m.type === 1 ? 4 : 2);
		}
	},

	buildFirstCutInActiveProject : function () {
		if (!app.project || !app.project.path) {
			alert('Open the .prproj created by sailvue first.');
			return;
		}
		var manifestPath = app.project.path.replace(/\.prproj$/i, '') + '.sailvue-premiere.json';
		if (!new File(manifestPath).exists) {
			var picked = File.openDialog('Select the sailvue manifest (.sailvue-premiere.json)', '*.json', false);
			if (!picked) { return; }
			manifestPath = picked.fsName;
		}
		$._PPP_.updateEventPanel('First cut: using manifest ' + manifestPath);
		var res = $._PPP_.buildFirstCut(manifestPath).split('\n');
		var warnings = [];
		for (var i = 1; i < res.length; i++) { if (res[i].length > 0) { warnings.push(res[i]); } }
		if (res[0] !== 'OK') {
			alert('Build First Cut failed:\n' + res[0] + (warnings.length ? '\n\nWarnings:\n' + warnings.join('\n') : ''));
			return;
		}
		app.project.save();
		alert('First cut built and saved.\n\nNext step: set Direction Lock on each .insv clip in bin ' +
			'10-FOOTAGE/10-INSTA-360, one at a time (Source Settings is greyed out when several clips are selected): ' +
			'right-click the clip > Modify > Source Settings..., tick Direction Lock, Confirm.' +
			(warnings.length ? '\n\nWarnings:\n' + warnings.join('\n') : ''));
	},

	// Places the span [inSec, outSec) of a project item on the track at t, through the item's in and out
	// points, which are cleared again so the bin item stays whole. Returns the track item, or null.
	placePiece : function (track, item, inSec, outSec, t) {
		item.setInPoint(inSec, 4);    // 4: video and audio
		item.setOutPoint(outSec, 4);
		track.overwriteClip(item, t);
		item.clearInPoint();
		item.clearOutPoint();
		return $._PPP_.findTrackItem(track, item, t);
	},

	// A time in the sequence as its nearest frame: seconds, and the timecode the razor takes
	frameTime : function (seq, sec) {
		var frameTicks = Number(seq.timebase), frame = Math.round(sec / (frameTicks / 254016000000)), time = new Time();
		time.ticks = String(frame * frameTicks);
		return {sec: frame * frameTicks / 254016000000, text: time.getFormatted(seq.getSettings().videoFrameRate, seq.videoDisplayFormat)};
	},

	// Places the span [inSec, outSec) of an overlay or pilot clip on the video track at t, up to end, and cuts it at the
	// times "splits". These clips have a frame a second, and Premiere takes only whole seconds of them: so whole seconds
	// that cover the span are placed, in step with the camera, and what is too much is cut off. Returns false if it was not.
	placeSlowPiece : function (seq, trackIndex, item, inSec, outSec, t, end, splits) {
		var track = seq.videoTracks[trackIndex], frameSec = Number(seq.timebase) / 254016000000, i;
		function at(sec) { return $._PPP_.frameTime(seq, sec); }
		var from = Math.floor(inSec + 0.001), head = at(t - Math.max(0, inSec - from)).sec;
		var to = Math.ceil(outSec + 2 * frameSec);
		for (i = 0; i < track.clips.numItems; i++) {
			// Another clip would lose its end
			if (track.clips[i].start.seconds < t - frameSec / 2 && track.clips[i].end.seconds > head + frameSec / 2) {
				$._PPP_.placePiece(track, item, inSec, outSec, t);
				return false;
			}
		}
		$._PPP_.placePiece(track, item, from, to, head);
		var cuts = [t].concat(splits, [end]), qeTrack = qe.project.getActiveSequence().getVideoTrackAt(trackIndex);
		for (var c = 0; c < cuts.length; c++) {
			var cut = at(cuts[c]);
			for (i = 0; i < track.clips.numItems; i++) {
				if (cut.sec > track.clips[i].start.seconds + frameSec / 2 && cut.sec < track.clips[i].end.seconds - frameSec / 2) {
					qeTrack.razor(cut.text, true, true);
					break;
				}
			}
		}
		var exact = true;
		for (i = track.clips.numItems - 1; i >= 0; i--) {
			var clip = track.clips[i], a = clip.start.seconds, b = clip.end.seconds;
			if (b < head + frameSec / 2) { continue; }   // From before
			if (b < t + frameSec / 2 || a > end - frameSec / 2) { clip.remove(false, false); }
			else if (a < t - frameSec / 2 || b > end + frameSec / 2) { exact = false; }
		}
		return exact;
	},

	// The first cut of manifest version 2: the pieces of "cut" one after another from t. Race pieces are spans
	// of race.mov, on the maps track; camera pieces are spans of a camera clip on V1, with the same span of its
	// overlay and pilot clip. Returns where the cut ends.
	buildRaceCut : function (manifest, seq, v1, mapsTrack, overlayTrack, pilotTrack, insvBin, pilotBin, overlayBin, t, warn) {
		var raceBin = $._PPP_.getOrCreateBinByPath('10-FOOTAGE/35-RACE');
		var raceItem = $._PPP_.getOrImportItem(manifest.race, raceBin);
		if (!raceItem) { warn('Cannot import ' + manifest.race); }
		if (raceItem) {
			// A clip marker on each leg of race.mov, "> " and where the leg begins: it shows on its piece
			var legMarkers = [];
			for (var r = 0; r < manifest.cut.length; r++) {
				var leg = manifest.cut[r].race;
				if (leg && leg.marker) {
					legMarkers.push({name: leg.marker, inMs: leg.inSec * 1000, outMs: leg.outSec * 1000,
						type: 0, uuid: '', chapterClipFileName: ''});
				}
			}
			$._PPP_.setChapterMarkers(raceItem, legMarkers);
		}
		var items = [];   // Per clip index: {insv, overlay, pilot}, imported on first use
		function clipItems(c) {
			if (items[c]) { return items[c]; }
			var clip = manifest.clips[c];
			var it = {insv: $._PPP_.getOrImportItem(clip.path, insvBin), overlay: null, pilot: null};
			if (!it.insv) { warn('Cannot import ' + clip.path); }
			if (clip.overlay) {
				it.overlay = $._PPP_.getOrImportItem(clip.overlay, overlayBin);
				if (it.overlay) { $._PPP_.setChapterMarkers(it.overlay, clip.markers); }
				else { warn('Cannot import ' + clip.overlay); }
			} else { warn('No overlay for ' + clip.path); }
			if (clip.pilot) {
				it.pilot = $._PPP_.getOrImportItem(clip.pilot, pilotBin);
				if (it.pilot) { $._PPP_.setChapterMarkers(it.pilot, clip.markers); }
				else { warn('Cannot import ' + clip.pilot); }
			} else { warn('No pilot clip for ' + clip.path); }
			items[c] = it;
			return it;
		}

		// Camera pieces that follow each other in one clip: their overlay is placed once, and cut between them
		var run = null, inexact = 0;
		function placeRun() {
			if (!run) { return; }
			var tracks = [[overlayTrack, run.items.overlay], [pilotTrack, run.items.pilot]];
			for (var k = 0; k < tracks.length; k++) {
				if (!tracks[k][1]) { continue; }
				for (var n = 0; n < seq.videoTracks.numTracks; n++) {
					if (seq.videoTracks[n].name !== tracks[k][0].name) { continue; }
					if (!$._PPP_.placeSlowPiece(seq, n, tracks[k][1], run.inMs / 1000, run.outMs / 1000, run.t, run.end, run.splits)) { inexact++; }
					break;
				}
			}
			run = null;
		}

		for (var i = 0; i < manifest.cut.length; i++) {
			var piece = manifest.cut[i];
			if (piece.race) {
				placeRun();
				if (!raceItem) { continue; }
				var raceTi = $._PPP_.placePiece(mapsTrack, raceItem, piece.race.inSec, piece.race.outSec, t);
				if (raceTi) { t = raceTi.end.seconds; }
				else { warn('Cannot find ' + manifest.race + ' on ' + mapsTrack.name + ' after insert'); }
				continue;
			}
			var cam = piece.camera;
			var clip = manifest.clips[cam.clip];
			var it = clipItems(cam.clip);
			if (!it.insv) { continue; }
			var inSec = cam.inMs / 1000, outSec = cam.outMs / 1000;
			var v1Item = $._PPP_.placePiece(v1, it.insv, inSec, outSec, t);
			if (!v1Item) { warn('Cannot find ' + clip.path + ' on V1 after insert'); continue; }
			$._PPP_.applyReframe(0, v1Item);
			// Re-read the track item after the QE change, then take its real end
			v1Item = $._PPP_.findTrackItem(v1, it.insv, t);
			var next = v1Item ? v1Item.end.seconds : t + (outSec - inSec);
			if (run && run.clip === cam.clip && run.outMs === cam.inMs) { run.splits.push(t); }
			else {
				placeRun();
				run = {clip: cam.clip, items: it, inMs: cam.inMs, t: t, splits: []};
			}
			run.outMs = cam.outMs;
			run.end = next;
			t = next;
		}
		placeRun();
		if (inexact) { warn(inexact + ' overlays or pilot clips could not be trimmed to the frame: they may be up to a second off'); }
		return t;
	},

	// The narration of the export: the MP3s on the audio track "voiceover", and its captions. shiftSec: how much later
	// than it was written for the cut begins, as the template's intro has another length
	placeVoiceover : function (voiceover, seq, shiftSec, shiftedSrtPath, warn) {
		var i, track = null;
		for (i = 0; i < seq.audioTracks.numTracks; i++) {
			if (seq.audioTracks[i].name === 'voiceover') { track = seq.audioTracks[i]; }
		}
		if (!track) { warn('No audio track "voiceover" in 01-FIRST-CUT: the narration was not placed'); return; }
		if (Math.abs(shiftSec) < 0.05) { shiftSec = 0; }
		var bin = $._PPP_.getOrCreateBinByPath('60-VOICEOVER');
		if (!bin) { warn('No bin 60-VOICEOVER: the narration was not placed'); return; }

		// All at once: one by one takes long
		function imported() {
			var byPath = {};
			for (var c = 0; c < bin.children.numItems; c++) {
				var child = bin.children[c];
				if (child && typeof child.getMediaPath === 'function') { byPath[child.getMediaPath()] = child; }
			}
			return byPath;
		}
		var have = imported(), files = [];
		for (i = 0; i < voiceover.lines.length; i++) {
			var path = new File(voiceover.lines[i].file).fsName;
			if (!have[path]) { files.push(path); }
		}
		if (files.length) { app.project.importFiles(files, true, bin, false); }
		have = imported();
		for (i = 0; i < voiceover.lines.length; i++) {
			var line = voiceover.lines[i];
			var item = have[new File(line.file).fsName];
			if (item) { track.overwriteClip(item, Math.max(0, line.startSec + shiftSec)); }
			else { warn('Cannot import ' + line.file); }
		}
		if (voiceover.missing > 0) { warn(voiceover.missing + ' lines of the narration have no voice'); }

		var srtPath = voiceover.srt;
		if (shiftSec !== 0) {
			$._PPP_.writeShiftedSrt(srtPath, shiftedSrtPath, shiftSec);
			srtPath = shiftedSrtPath;
			$._PPP_.updateEventPanel('First cut: the narration was moved by ' + shiftSec.toFixed(2) + ' s, as the intro has another length');
		}
		var srtItem = $._PPP_.getOrImportItem(srtPath, bin);
		if (srtItem) { seq.createCaptionTrack(srtItem, 0); }
		else { warn('Cannot import the captions ' + srtPath); }

		try { $._PPP_.cutFootageAt(seq, $._PPP_.voiceoverCuts(voiceover, track, shiftSec), warn); }
		catch (ex) { warn('The footage was not cut at the voices: ' + ex.message); }
	},

	// Where to cut the footage for the voices, sec: where each line begins and ends. Joined lines are one. When the next
	// line begins right after, the cut is there only, instead of leaving a sliver of a few frames.
	voiceoverCuts : function (voiceover, track, shiftSec) {
		var MIN_PIECE_SEC = 0.25;
		var placed = [], spans = [], i;
		for (i = 0; i < track.clips.numItems; i++) {
			placed.push({start: track.clips[i].start.seconds, end: track.clips[i].end.seconds});
		}
		for (i = 0; i < voiceover.lines.length; i++) {
			var line = voiceover.lines[i], at = Math.max(0, line.startSec + shiftSec), clip = null;
			for (var p = 0; p < placed.length; p++) {
				if (Math.abs(placed[p].start - at) < 0.05) { clip = placed[p]; }
			}
			if (!clip) { continue; }
			if (line.joined && spans.length) { spans[spans.length - 1].end = clip.end; }
			else { spans.push({start: clip.start, end: clip.end}); }
		}
		var cuts = [];
		for (i = 0; i < spans.length; i++) {
			cuts.push(spans[i].start);
			if (i + 1 >= spans.length || spans[i + 1].start - spans[i].end >= MIN_PIECE_SEC) { cuts.push(spans[i].end); }
		}
		return cuts;
	},

	// Cuts the clips of all tracks but the voices at these times. Only QE has a razor. It is not supported by Adobe, has
	// failed without an error in some versions, and unlinks picture and sound: so the clips are counted, and linked again.
	cutFootageAt : function (seq, cuts, warn) {
		var frameSec = Number(seq.timebase) / 254016000000, times = [], c;
		for (c = 0; c < cuts.length; c++) { times.push($._PPP_.frameTime(seq, cuts[c])); }
		var qeSeq = qe.project.getActiveSequence();
		var wanted = 0, made = 0;
		function cutTrack(track, qeTrack) {
			var clips = [], i;
			for (i = 0; i < track.clips.numItems; i++) {
				clips.push({start: track.clips[i].start.seconds, end: track.clips[i].end.seconds});
			}
			var todo = 0;
			for (var k = 0; k < times.length; k++) {
				for (i = 0; i < clips.length; i++) {
					// Not where a clip begins or ends already
					if (times[k].sec > clips[i].start + frameSec / 2 && times[k].sec < clips[i].end - frameSec / 2) {
						qeTrack.razor(times[k].text, true, true);
						todo++;
						break;
					}
				}
			}
			wanted += todo;
			made += track.clips.numItems - clips.length;
		}
		var t;
		for (t = 0; t < seq.videoTracks.numTracks; t++) { cutTrack(seq.videoTracks[t], qeSeq.getVideoTrackAt(t)); }
		for (t = 0; t < seq.audioTracks.numTracks; t++) {
			if (seq.audioTracks[t].name !== 'voiceover') { cutTrack(seq.audioTracks[t], qeSeq.getAudioTrackAt(t)); }
		}
		if (made !== wanted) {
			warn('The footage was to be cut at the voices in ' + wanted + ' places, but Premiere made ' + made + ' cuts');
		} else {
			$._PPP_.updateEventPanel('First cut: ' + made + ' cuts in the footage, at ' + times.length + ' starts and ends of voices');
		}
		if (made > 0) { $._PPP_.linkCutClips(seq, times, frameSec); }
	},

	// Links the camera clips on V1 that begin or end at one of the times with their sound
	linkCutClips : function (seq, times, frameSec) {
		function near(a, b) { return Math.abs(a - b) < frameSec / 2; }
		function key(clip) { return clip.projectItem ? clip.projectItem.nodeId + '@' + Math.round(clip.start.seconds / frameSec) : ''; }
		var sound = {}, i, k;
		for (var t = 0; t < seq.audioTracks.numTracks; t++) {
			var track = seq.audioTracks[t];
			if (track.name === 'voiceover') { continue; }
			for (i = 0; i < track.clips.numItems; i++) {
				k = key(track.clips[i]);
				if (!sound[k]) { sound[k] = []; }
				sound[k].push(track.clips[i]);
			}
		}
		var old = seq.getSelection();
		for (i = 0; i < old.length; i++) { old[i].setSelected(false, false); }
		var v1 = seq.videoTracks[0];
		for (i = 0; i < v1.clips.numItems; i++) {
			var clip = v1.clips[i], cut = false;
			for (var c = 0; c < times.length && !cut; c++) {
				cut = near(times[c].sec, clip.start.seconds) || near(times[c].sec, clip.end.seconds);
			}
			var parts = cut ? sound[key(clip)] : null;
			if (!parts) { continue; }
			parts = [clip].concat(parts);
			for (k = 0; k < parts.length; k++) { parts[k].setSelected(true, false); }
			seq.linkSelection();
			for (k = 0; k < parts.length; k++) { parts[k].setSelected(false, false); }
		}
	},

	// Copies an .srt with all its times moved
	writeShiftedSrt : function (fromPath, toPath, shiftSec) {
		function pad(n, digits) { var s = String(n); while (s.length < digits) { s = '0' + s; } return s; }
		function moved(all, h, m, s, ms) {
			var t = Math.max(0, Math.round((Number(h) * 3600 + Number(m) * 60 + Number(s) + shiftSec) * 1000) + Number(ms));
			return pad(Math.floor(t / 3600000), 2) + ':' + pad(Math.floor(t / 60000) % 60, 2) + ':' +
				pad(Math.floor(t / 1000) % 60, 2) + ',' + pad(t % 1000, 3);
		}
		var from = new File(fromPath), to = new File(toPath);
		from.encoding = 'UTF8';
		to.encoding = 'UTF8';
		to.lineFeed = 'Unix';
		if (!from.open('r')) { throw new Error('Cannot read ' + fromPath); }
		var lines = from.read().split('\n');
		from.close();
		for (var i = 0; i < lines.length; i++) {
			if (lines[i].indexOf('-->') >= 0) { lines[i] = lines[i].replace(/(\d+):(\d+):(\d+),(\d+)/g, moved); }
		}
		if (!to.open('w')) { throw new Error('Cannot write ' + toPath); }
		to.write(lines.join('\n'));
		to.close();
	},

	buildFirstCut : function (manifestPath) {
		var warnings = [];
		function warn(s) { warnings.push(s); $._PPP_.updateEventPanel('First cut: ' + s); }
		try {
			var mf = new File(manifestPath);
			mf.encoding = 'UTF8';
			if (!mf.open('r')) { throw new Error('Cannot read ' + manifestPath); }
			var manifest = eval('(' + mf.read() + ')');   // JSON written by sailvue
			mf.close();
			// 1: whole clips; 2 adds the cut with the race animation in pieces between the mark roundings
			if (manifest.version !== 1 && manifest.version !== 2) { throw new Error('Unsupported manifest version ' + manifest.version); }

			// Template contract
			var seq = null;
			for (var s = 0; s < app.project.sequences.numSequences; s++) {
				if (app.project.sequences[s].name === '01-FIRST-CUT') { seq = app.project.sequences[s]; }
			}
			if (!seq) { throw new Error('Sequence 01-FIRST-CUT not found in template'); }
			app.project.openSequence(seq.sequenceID);
			app.project.activeSequence = seq;
			var v1 = seq.videoTracks[0];
			// The template may already hold clips (e.g. an intro) at the start: keep them, and
			// refuse only if one of the manifest's camera clips is already on V1.
			var manifestPaths = {};
			for (var mc = 0; mc < manifest.clips.length; mc++) { manifestPaths[new File(manifest.clips[mc].path).fsName] = true; }
			for (var vc = 0; vc < v1.clips.numItems; vc++) {
				var pi = v1.clips[vc].projectItem;
				if (pi && typeof pi.getMediaPath === 'function' && manifestPaths[pi.getMediaPath()]) {
					throw new Error('01-FIRST-CUT already has ' + pi.name + ' on V1; the first cut was already built in this project');
				}
			}
			var overlayTrack = $._PPP_.findVideoTrackByName(seq, 'sailvue');
			var pilotTrack = $._PPP_.findVideoTrackByName(seq, 'pilots');
			if (!overlayTrack) { throw new Error('Video track "sailvue" not found in 01-FIRST-CUT'); }
			if (!pilotTrack) { throw new Error('Video track "pilots" not found in 01-FIRST-CUT'); }
			// The maps (route and race animation) go on their own track, so they can be moved without touching
			// the live coverage on V1. Templates made before it have none: the maps go on V1.
			var mapsTrack = $._PPP_.findVideoTrackByName(seq, 'maps');
			if (!mapsTrack) {
				warn('No video track "maps" in 01-FIRST-CUT: the maps go on V1. Add a video track "maps" above the others to the template.');
				mapsTrack = v1;
			}
			if (!$._PPP_.findRootBin('10-FOOTAGE')) { throw new Error('Bin 10-FOOTAGE not found in template'); }

			app.enableQE();
			var effects = qe.project.getVideoEffectList();
			var haveReframe = false;
			for (var e = 0; e < effects.length; e++) {
				if (effects[e] === $._PPP_.REFRAME_V2_EFFECT_NAME) { haveReframe = true; }
			}
			if (!haveReframe) { throw new Error('Effect "' + $._PPP_.REFRAME_V2_EFFECT_NAME + '" is not installed'); }

			var insvBin = $._PPP_.getOrCreateBinByPath('10-FOOTAGE/10-INSTA-360');
			var pilotBin = $._PPP_.getOrCreateBinByPath('10-FOOTAGE/40-PILOTS');
			var overlayBin = $._PPP_.getOrCreateBinByPath('10-FOOTAGE/50-INSTR-OVERLAYS');

			// Start after the last clip already in the sequence (on any video track)
			var t = 0;
			for (var vt = 0; vt < seq.videoTracks.numTracks; vt++) {
				var trk = seq.videoTracks[vt];
				for (var ci = 0; ci < trk.clips.numItems; ci++) {
					if (trk.clips[ci].end.seconds > t) { t = trk.clips[ci].end.seconds; }
				}
			}
			if (t > 0) { $._PPP_.updateEventPanel('First cut: template content ends at ' + t.toFixed(3) + ' s; camera clips start there'); }
			var introSec = t;

			// Last, so that no camera sound is put over the voices. The cut is good without them.
			var finish = function () {
				// The pilot clips are there when wanted: the eye of their track shows them
				try { pilotTrack.setMute(1); } catch (ex) { warn('The track "pilots" could not be hidden: ' + ex.message); }
				if (manifest.voiceover) {
					try {
						var written = manifest.voiceover.introSec;   // Not known for narrations from before
						$._PPP_.placeVoiceover(manifest.voiceover, seq, typeof written === 'number' ? introSec - written : 0,
							manifestPath.replace(/\.sailvue-premiere\.json$/, '') + '-narrative.srt', warn);
					} catch (ex) { warn('The narration was not placed: ' + ex.message); }
				}
				return 'OK\n' + warnings.join('\n');
			};

			// Route animation, if sailvue made one: on V1 before the camera clips
			if (manifest.route) {
				var routeBin = $._PPP_.getOrCreateBinByPath('10-FOOTAGE/30-ROUTE');
				var routeItem = $._PPP_.getOrImportItem(manifest.route, routeBin);
				if (routeItem) {
					mapsTrack.overwriteClip(routeItem, t);
					var routeTrackItem = $._PPP_.findTrackItem(mapsTrack, routeItem, t);
					if (routeTrackItem) { t = routeTrackItem.end.seconds; }
					else { warn('Cannot find ' + manifest.route + ' on ' + mapsTrack.name + ' after insert'); }
				} else { warn('Cannot import ' + manifest.route); }
			}
			if (manifest.cut && manifest.cut.length && manifest.race) {
				t = $._PPP_.buildRaceCut(manifest, seq, v1, mapsTrack, overlayTrack, pilotTrack, insvBin, pilotBin, overlayBin, t, warn);
				return finish();
			}
			// Race animation, if sailvue made one: on V1 after the route animation
			if (manifest.race) {
				var raceBin = $._PPP_.getOrCreateBinByPath('10-FOOTAGE/35-RACE');
				var raceItem = $._PPP_.getOrImportItem(manifest.race, raceBin);
				if (raceItem) {
					mapsTrack.overwriteClip(raceItem, t);
					var raceTrackItem = $._PPP_.findTrackItem(mapsTrack, raceItem, t);
					if (raceTrackItem) { t = raceTrackItem.end.seconds; }
					else { warn('Cannot find ' + manifest.race + ' on ' + mapsTrack.name + ' after insert'); }
				} else { warn('Cannot import ' + manifest.race); }
			}
			for (var c = 0; c < manifest.clips.length; c++) {
				var clip = manifest.clips[c];
				var insvItem = $._PPP_.getOrImportItem(clip.path, insvBin);
				if (!insvItem) { warn('Cannot import ' + clip.path); continue; }

				v1.overwriteClip(insvItem, t);
				var v1Item = $._PPP_.findTrackItem(v1, insvItem, t);
				if (!v1Item) { warn('Cannot find ' + clip.path + ' on V1 after insert'); continue; }
				$._PPP_.applyReframe(0, v1Item);
				// Re-read the track item after the QE change, then take its real end
				v1Item = $._PPP_.findTrackItem(v1, insvItem, t);
				var next = v1Item.end.seconds;

				if (clip.overlay) {
					var ovItem = $._PPP_.getOrImportItem(clip.overlay, overlayBin);
					if (ovItem) {
						overlayTrack.overwriteClip(ovItem, t);
						$._PPP_.setChapterMarkers(ovItem, clip.markers);
					} else { warn('Cannot import ' + clip.overlay); }
				} else { warn('No overlay for ' + clip.path); }

				if (clip.pilot) {
					var plItem = $._PPP_.getOrImportItem(clip.pilot, pilotBin);
					if (plItem) {
						pilotTrack.overwriteClip(plItem, t);
						$._PPP_.setChapterMarkers(plItem, clip.markers);
					} else { warn('Cannot import ' + clip.pilot); }
				} else { warn('No pilot clip for ' + clip.path); }

				t = next;
			}
			return finish();
		} catch (ex) {
			return 'ERROR: ' + ex.message + (ex.line ? ' (line ' + ex.line + ')' : '') + '\n' + warnings.join('\n');
		}
	},

	exportSequenceMarkersTxt : function () {
		var seq = app.project.activeSequence;
		if (!seq) {
			$._PPP_.updateEventPanel('No active sequence to export sequence markers.');
			return;
		}
		var markers = seq.markers;
		if (!markers || markers.numMarkers === 0) {
			$._PPP_.updateEventPanel('Active sequence has no markers to export.');
			return;
		}
		var fileToOpen = File.saveDialog('Save sequence markers as .txt', '*.txt');
		if (!fileToOpen) {
			$._PPP_.updateEventPanel('No valid output file chosen.');
			return;
		}
		function pad2(n){ return (n < 10 ? '0' : '') + n; }
		fileToOpen.encoding = 'UTF8';
		fileToOpen.open('w', 'TEXT', '????');
		// Iterate markers using getFirstMarker/getNextMarker to ensure correct order
		for (var m = markers.getFirstMarker(); m !== undefined; m = markers.getNextMarker(m)) {
			var totalSeconds = Math.floor(m.start.seconds);
			var minutes = Math.floor(totalSeconds / 60);
			var seconds = totalSeconds % 60;
			var timeStr = pad2(minutes) + ':' + pad2(seconds);
			var name = m.name ? m.name : '';
			var desc = m.comments ? m.comments : '';
			fileToOpen.write(timeStr + ' ' + name + ' ' + desc + '\n');
		}
		fileToOpen.close();
		$._PPP_.updateEventPanel('Exported sequence markers to ' + fileToOpen.fsName);
	},

	// A map clip: the route or race animation, by its bin or its file
	isMapItem : function (trackItem) {
		var pi = trackItem.projectItem;
		if (!pi) { return false; }
		var path = (typeof pi.getMediaPath === 'function' ? pi.getMediaPath() : '') || '';
		var tree = pi.treePath || '';
		return /(^|[\/\\])(route|race)\.mov$/i.test(path) || tree.indexOf('30-ROUTE') >= 0 || tree.indexOf('35-RACE') >= 0;
	},

	// "Select map with voiceover": with map clips selected, also selects the voiceover lines that start on them
	// and sets In/Out to their span. Scripts cannot select captions: the editor adds the cues between In and Out.
	selectMapWithVoiceover : function () {
		var seq = app.project.activeSequence;
		if (!seq) { $._PPP_.updateEventPanel('Select map: no active sequence'); return; }
		var maps = [];
		for (var vt = 0; vt < seq.videoTracks.numTracks; vt++) {
			var trk = seq.videoTracks[vt];
			var onMaps = trk.name === 'maps';
			for (var i = 0; i < trk.clips.numItems; i++) {
				var ti = trk.clips[i];
				if (ti.isSelected() && (onMaps || $._PPP_.isMapItem(ti))) { maps.push(ti); }
			}
		}
		if (maps.length === 0) {
			alert('Select a map clip (route or race animation) first.');
			return;
		}
		maps.sort(function (a, b) { return a.start.seconds - b.start.seconds; });

		var voiceOverTrack = null;
		for (var at = 0; at < seq.audioTracks.numTracks; at++) {
			if (seq.audioTracks[at].name === 'voiceover') { voiceOverTrack = seq.audioTracks[at]; }
		}
		var TOLERANCE_SEC = 0.05;   // A line placed at the map's start may sit a fraction of a frame before it
		var lines = 0;
		if (voiceOverTrack) {
			for (var c = 0; c < voiceOverTrack.clips.numItems; c++) {
				var vo = voiceOverTrack.clips[c];
				var start = vo.start.seconds;
				for (var m = 0; m < maps.length; m++) {
					if (start >= maps[m].start.seconds - TOLERANCE_SEC && start < maps[m].end.seconds - TOLERANCE_SEC) {
						vo.setSelected(true, true);
						lines++;
						break;
					}
				}
			}
		}
		var from = maps[0].start.seconds, to = maps[maps.length - 1].end.seconds;
		seq.setInPoint(from);
		seq.setOutPoint(to);
		function mmss(sec) {
			var s = Math.floor(sec);
			return Math.floor(s / 60) + ':' + (s % 60 < 10 ? '0' : '') + (s % 60);
		}
		var names = [];
		for (var n = 0; n < maps.length; n++) { names.push(maps[n].name); }
		$._PPP_.updateEventPanel('Selected ' + names.join(', ') + ' (' + mmss(from) + '-' + mmss(to) + ') and ' + lines +
			' voiceover lines' + (voiceOverTrack ? '' : ' (no audio track "voiceover")') +
			'; In/Out set. Add the captions between In and Out with Shift-click.');
	},

	insertSailVueVoiceOver : function () {
		var destBin = app.project.getInsertionBin();
		if ( destBin ) {
			$._PPP_.updateEventPanel("destBin.name [" + destBin.name + "] treePath [" + destBin.treePath + "]");
			if ( !isInVoiceOverBin(destBin) ) {
				alert("Please select 60-VOICEOVER bin or one of its child bins");
				return;
			}

			var srtFile = File.openDialog("Choose .SRT file to import", // title
				"Subtitles:*.srt", // filter available files?
				false); // allow multiple?

			if ( !srtFile ){
				return;
			}

			// Check if this file is already imported
			var srtProjectItem = null;
			var projItemIdx;
			for (projItemIdx = 0; projItemIdx < destBin.children.numItems; projItemIdx++) {
				if (destBin.children[projItemIdx].getMediaPath() === srtFile.fsName) {
					srtProjectItem = destBin.children[projItemIdx];
					break;
				}
			}

			if ( srtProjectItem === null ){
				// Import .SRT file
				$._PPP_.updateEventPanel("Importing  [" + srtFile.fsName + "]");
				var importThese = [];
				importThese.push(srtFile.fsName);
				app.project.importFiles(importThese,
					true,
					destBin,
					false);
				for (projItemIdx = 0; projItemIdx < destBin.children.numItems; projItemIdx++) {
					if (destBin.children[projItemIdx].getMediaPath() === srtFile.fsName) {
						srtProjectItem = destBin.children[projItemIdx];
						break;
					}
				}
			}else{
				// Don't import, just refresh media
				$._PPP_.updateEventPanel("Refreshing media for [" + srtProjectItem + "]");
				srtProjectItem.refreshMedia();
			}
			// Create caption track
			if ( srtProjectItem === null ){
				alert("Failed to import " + srtFile.fsName);
				return
			}
			var activeSeq = app.project.activeSequence;
			if (activeSeq) {
				var startAtTime = 0;
				activeSeq.createCaptionTrack(srtProjectItem, startAtTime);
			} else {
				alert("No active sequence.");
			}

			// Get list of MP3 files in the same folder as SRT file and import them
			var srtPath = srtFile.path;
			var srtFolder = new Folder(srtPath);
			var files = srtFolder.getFiles("*.mp3");

			$._PPP_.updateEventPanel("Found " + files.length + " MP3 files in " + srtPath);

			// Get list of already imported MP3 files
			var mp3ProjectItemsMediaNames = [];
			for (projItemIdx = 0; projItemIdx < destBin.children.numItems; projItemIdx++) {
				destBin.children[projItemIdx].refreshMedia();  // Just in case
				mp3ProjectItemsMediaNames.push(destBin.children[projItemIdx].getMediaPath())
			}
			$._PPP_.updateEventPanel("Found " + mp3ProjectItemsMediaNames.length + " project items ");

			var filesToImport = [];
			var i;
			for ( i = 0; i < files.length; i++) {
				if ( ! isInArray(files[i].fsName, mp3ProjectItemsMediaNames) ){
					filesToImport.push(files[i].fsName);
				}else{
				}
			}
			$._PPP_.updateEventPanel("Import " + filesToImport.length + " files ");

			if ( filesToImport.length > 0 ) {
				$._PPP_.updateEventPanel("Import " + filesToImport.length + " MP3 files");
				app.project.importFiles(filesToImport, false, destBin, false);
			}else{
				$._PPP_.updateEventPanel("No new MP3 to import");
			}

			// Now put these MP3 files on the audio track
			// Add video track to keep sailvue overlays
			var tracks = activeSeq.audioTracks;
			var voiceOverTrack = null;
			for (i = 0; i < tracks.numTracks; i++) {
				if (tracks[i].name === "voiceover") {
					voiceOverTrack = tracks[i];
					break;
				}
			}

			if( voiceOverTrack === null ){
				alert("Please add a audio track named 'voiceover' to the sequence.");
				return;
			}

			// Create map of the clips indexed by the chapter number
			var clips = {};
			for (i = 0; i < destBin.children.numItems; i++) {
				var projectItem = destBin.children[i];
				var ext = projectItem.name.split('.').pop();
				if (ext.toLowerCase() === "mp3") {
					var t = projectItem.name.split("-");
					var chapter_num = Number(t[0]);
					clips[chapter_num] = projectItem;
				}
			}

			// Now read the .SRT file and insert the clips
			$._PPP_.updateEventPanel("Opening " + srtFile.fsName);
			srtFile.open("r", "TEXT", "????");
			$._PPP_.updateEventPanel("Reading " + srtFile.fsName);
			var fileContents = srtFile.read();
			$._PPP_.updateEventPanel("Splitting " + srtFile.fsName);
			var allTextLines = fileContents.split("\n");
			$._PPP_.updateEventPanel("Found " + allTextLines.length + " lines in " + srtFile.fsName);

			var gotChapter = false;
			var gotTimeCode	= false
			var gotText		= false
			var text = ""
			for(i=0; i < allTextLines.length; i++) {
				var line = allTextLines[i];
				if (!gotChapter) {
					if (line.length > 0) {
						var chapter = Number(line);
						if (clips[chapter]) {
							// $._PPP_.updateEventPanel("Chapter " + chapter + " found");
							gotChapter = true;
						}
					}
				} else if (!gotTimeCode) {
					if (line.length > 0) {
						// Parse time code line 00:02:16,612 --> 00:02:19,376
						var from = line.split("-->")[0];
						var fromParts = from.split(":");
						var fromSeconds = Number(fromParts[0]) * 3600 + Number(fromParts[1]) * 60 + Number(fromParts[2].replace(",", ".").replace(/\s+$/, ""));
						// $._PPP_.updateEventPanel("TimeCode " + timeCode + " found, seconds=" + fromSeconds);
						gotTimeCode = true;
					}
				} else if (!gotText) {
					if (line.length > 0) {
						text += line + "\n";
					} else {
						// $._PPP_.updateEventPanel("Text " + text + " found");
						gotText = true;
					}
				}
				if ( gotChapter && gotTimeCode && gotText) {
					// Insert the clip
					var clipInTime = new Time();
					clipInTime.seconds = fromSeconds;
					// $._PPP_.updateEventPanel("Inserting " + clips[chapter].name + " at " + fromSeconds);
					voiceOverTrack.overwriteClip(clips[chapter], clipInTime.seconds);
					gotChapter = false;
					gotTimeCode = false;
					gotText = false;
					text = "";
				}

			}


		}else{
			alert("Please select 60-VOICEOVER bin or one of its child bins");
		}
	},

	// The PProPanel sample (and the old full SailvuePanel) bind handlers that pop up an event message on every
	// selection or sequence change. Bindings outlive the panel that made them, and Premiere keeps one handler
	// per event, so rebinding to a no-op silences them.
	silenceSampleEventHandlers : function () {
		var events = [
			'onActiveSequenceSelectionChanged',
			'onActiveSequenceStructureChanged',
			'onActiveSequenceTrackItemAdded',
			'onActiveSequenceTrackItemRemoved',
			'onProjectChanged',
			'onSequenceActivated'
		];
		for (var i = 0; i < events.length; i++) {
			app.bind(events[i], function () {});
		}
	},

	keepPanelLoaded : function () {
		app.setExtensionPersistent("com.adobe.SailvuePanel", 0); // 0, while testing (to enable rapid reload); 1 for "Never unload me, even when not visible."
	},

	updateEventPanel : function (message) {
		app.setSDKEventMessage(message, 'info');
		/*app.setSDKEventMessage('Here is some information.', 'info');
		app.setSDKEventMessage('Here is a warning.', 'warning');
		app.setSDKEventMessage('Here is an error.', 'error');  // Very annoying; use sparingly.*/
	}
}
