/* eslint-disable no-undef */
/* eslint-disable no-unused-vars */

function onLoaded () {
	var csInterface = new CSInterface();

	loadJSX();
	setUpSettings();
	setUpButtons();

	updateThemeWithAppSkinInfo(csInterface.hostEnvironment.appSkinInfo);

	// Update the color of the panel when the theme color of the product changed.
	csInterface.addEventListener(CSInterface.THEME_COLOR_CHANGED_EVENT, onAppThemeColorChanged);

	csInterface.evalScript("$._PPP_.keepPanelLoaded()");
	csInterface.evalScript("$._PPP_.silenceSampleEventHandlers()");
}

// Takes the panel's background from Premiere; css/style.css has the colours that go with a dark or a light one
function updateThemeWithAppSkinInfo(appSkinInfo) {
	var color = appSkinInfo.panelBackgroundColor.color;
	var root = document.documentElement;
	root.style.setProperty("--background", "rgb(" + [color.red, color.green, color.blue].map(Math.round).join(",") + ")");
	root.classList.toggle("light", color.red > 127);
}

// The settings, sec, and what each is until it is changed
var SETTINGS = {pause_LINES: 2, pause_KEEP: 2};

function setting(id) {
	var value = parseFloat(document.getElementById(id).value);
	return isNaN(value) || value < 0 ? SETTINGS[id] : value;
}

// Shows the settings of the last time, and keeps them when they change
function setUpSettings() {
	Object.keys(SETTINGS).forEach(function (id) {
		var field = document.getElementById(id);
		var saved = null;
		try { saved = localStorage.getItem(id); } catch (e) { /* No storage: the defaults every time */ }
		field.value = saved === null ? SETTINGS[id] : saved;
		field.value = setting(id);
		field.addEventListener("change", function () {
			field.value = setting(id);
			try { localStorage.setItem(id, field.value); } catch (e) { /* As above */ }
		});
	});
}

function showStatus(text, isError) {
	var status = document.getElementById("status");
	status.textContent = text;
	status.className = isError ? "error" : "";
}

// Runs a script of the panel for a button. Nothing else can be started meanwhile; the scripts tell their results
// themselves, in a message or in Premiere's Events panel.
function onButton(id, busyText, script) {
	document.getElementById(id).addEventListener("click", function () {
		var controls = document.querySelectorAll("main button, main input, #btn_RELOAD");
		function enable(on) { controls.forEach(function (c) { c.disabled = !on; }); }
		enable(false);
		showStatus(busyText);
		// Let the panel show it: Premiere is busy until the script ends
		setTimeout(function () {
			evalScript(script(), function (result) {
				enable(true);
				var failed = result === "EvalScript error.";
				showStatus(failed ? "The script failed. Reload the panel and try again." : "", failed);
			});
		}, 50);
	});
}

function setUpButtons() {
	onButton("btn_FIRST_CUT", "Building the cuts\u2026", function () {
		return "$._PPP_.buildFirstCutInActiveProject({pauseSec: " + setting("pause_LINES") +
			", keepPauseSec: " + setting("pause_KEEP") + "})";
	});
	onButton("btn_SELECT_MAP", "Selecting\u2026", function () { return "$._PPP_.selectMapWithVoiceover()"; });
	onButton("btn_VOICEOVER", "Inserting the voices\u2026", function () { return "$._PPP_.insertSailVueVoiceOver()"; });
	onButton("btn_MARKERS_TXT", "Exporting\u2026", function () { return "$._PPP_.exportSequenceMarkersTxt()"; });
	document.getElementById("btn_RELOAD").addEventListener("click", function () { location.reload(); });
}

function onAppThemeColorChanged(event) {
	// Should get a latest HostEnvironment object from application.
	var skinInfo = JSON.parse(window.__adobe_cep__.getHostEnvironment()).appSkinInfo;
	// Gets the style information such as color info from the skinInfo, 
	// and redraw all UI controls of your extension according to the style info.
	updateThemeWithAppSkinInfo(skinInfo);
} 

/**
* Load JSX file into the scripting context of the product. All the jsx files in 
* folder [ExtensionRoot]/jsx & [ExtensionRoot]/jsx/[AppName] will be loaded.
*/
function loadJSX() {
	var csInterface = new CSInterface();

	// get the appName of the currently used app. For Premiere Pro it's "PPRO"
	var appName = csInterface.hostEnvironment.appName;
	var extensionPath = csInterface.getSystemPath(SystemPath.EXTENSION);

	// load general JSX script independent of appName
	var extensionRootGeneral = extensionPath + "/jsx/";
	csInterface.evalScript("$._ext.evalFiles(\"" + extensionRootGeneral + "\")");

	// load JSX scripts based on appName
	var extensionRootApp = extensionPath + "/jsx/" + appName + "/";
	csInterface.evalScript("$._ext.evalFiles(\"" + extensionRootApp + "\")");
}

function evalScript(script, callback) {
	new CSInterface().evalScript(script, callback);
}
