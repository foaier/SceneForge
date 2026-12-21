import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Forge"

Dialog {
    id: dialog
    objectName: "soundManagerDialog"
    required property var projects
    required property var audio
    required property var mixPreview
    property var baseline: ({})
    property string cueId: ""
    property bool dirty: false
    property string localError: ""
    readonly property var categories: [{label: qsTr("音乐"), value: "music"}, {label: qsTr("环境声"), value: "ambience"}, {label: qsTr("音效"), value: "effect"}]
    title: qsTr("音乐、环境声与音效")
    modal: true; focus: true; parent: Overlay.overlay; anchors.centerIn: parent
    width: Math.min(900, parent.width - 32); height: Math.min(800, parent.height - 32)
    function showManager() {
        load(projects.soundCues.length ? projects.soundCues[0].id : ""); open()
    }
    function showOrigin(id, candidateId) {
        var snapshot = projects.soundCueSnapshot(id)
        if (!snapshot.cue || snapshot.cue.id !== id || candidateId && !(snapshot.candidates || []).some(function(item) { return item.id === candidateId })) return false
        if (candidateId) { candidates.showLine(id); candidates.reload(candidateId) }
        else { load(id); open() }
        return true
    }
    function load(id) {
        cueId = id; baseline = projects.soundCueSnapshot(id); localError = ""
        var cue = baseline.cue || {}, d = cue.directions || {}
        titleField.text = cue.title || ""; language.text = cue.language || ""
        category.currentIndex = Math.max(0, categories.findIndex(item => item.value === cue.category))
        mood.text = d.mood || ""; tempo.text = d.tempo || ""; intensity.text = d.intensity || ""
        duration.text = d.duration || ""; usage.text = d.usage || ""
        position.text = String((cue.startMilliseconds || 0) / 1000); gain.text = String(cue.gain === undefined ? 1 : cue.gain)
        muted.checked = !!cue.muted; duck.checked = cue.duckForDialogue !== false
        var scenes = [{id: "", title: qsTr("本集") }]
        for (var s of projects.scenes) scenes.push(s)
        if (cue.sceneId && !scenes.some(item => item.id === cue.sceneId)) scenes.push({id: cue.sceneId, title: qsTr("原场次已移除")})
        scene.model = scenes; scene.currentIndex = Math.max(0, scenes.findIndex(item => item.id === (cue.sceneId || "")))
        loadShots(cue.shotId || ""); dirty = false
    }
    function loadShots(id) {
        var options = [{id: "", title: qsTr("不指定镜头") }], sceneId = scene.model[scene.currentIndex].id
        for (var s of projects.shots) if (s.sceneId === sceneId) options.push(s)
        if (id && !options.some(item => item.id === id)) options.push({id: id, title: qsTr("原镜头不在所选场次")})
        shot.model = options; shot.currentIndex = Math.max(0, options.findIndex(item => item.id === id))
    }
    function save() {
        var values = {title: titleField.text, category: categories[category.currentIndex].value, language: language.text,
            sceneId: scene.model[scene.currentIndex].id, shotId: shot.model[shot.currentIndex].id,
            directions: {mood: mood.text, tempo: tempo.text, intensity: intensity.text, duration: duration.text, usage: usage.text},
            startMilliseconds: position.text.trim() ? Math.round(Number(position.text) * 1000) : NaN,
            gain: gain.text.trim() ? Number(gain.text) : NaN, muted: muted.checked, duckForDialogue: duck.checked}
        if (!projects.saveSoundCue(baseline, values)) { localError = projects.errorMessage; return }
        load(cueId || projects.soundCues[projects.soundCues.length - 1].id)
    }
    onClosed: audio.cancel()
    AudioCandidateDialog { id: candidates; objectName: "soundCandidateDialog"; parent: dialog.parent; projects: dialog.projects; audio: dialog.audio; soundMode: true }
    SoundMixDialog { id: mix; projects: dialog.projects; audio: dialog.audio; picturePreview: dialog.mixPreview }
    Dialog {
        id: removal; objectName: "removeSoundConfirmation"; title: qsTr("移除此声音条目？")
        modal: true; parent: Overlay.overlay; anchors.centerIn: parent; standardButtons: Dialog.Ok | Dialog.Cancel
        Label { width: 340; wrapMode: Text.Wrap; text: qsTr("此条目的候选关系将移除，声音原件仍保留在作品内。") }
        onAccepted: { if (!dialog.projects.removeSoundCue(dialog.baseline)) dialog.localError = dialog.projects.errorMessage; else dialog.load("") }
    }
    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            ComboBox {
                id: choice; objectName: "soundCueChoice"; Layout.fillWidth: true; model: dialog.projects.soundCues; textRole: "title"
                displayText: currentIndex < 0 ? qsTr("新声音条目") : currentText
                Accessible.name: qsTr("声音条目"); enabled: !dialog.dirty && !dialog.audio.busy
                currentIndex: dialog.projects.soundCues.findIndex(item => item.id === dialog.cueId)
                onActivated: dialog.load(model[currentIndex].id)
            }
            Button { objectName: "newSoundCue"; icon.source: "icons/plus.svg"; text: qsTr("新建声音"); enabled: !dialog.dirty && !dialog.audio.busy; onClicked: dialog.load("") }
        }
        ScrollView {
            id: scroll; objectName: "soundEditorScroll"; Layout.fillWidth: true; Layout.fillHeight: true; contentWidth: availableWidth; clip: true
            ColumnLayout {
                width: scroll.availableWidth; enabled: !dialog.audio.busy; spacing: 10
                Label { visible: !!(dialog.baseline.cue || {}).positionUnresolved || !!(dialog.baseline.cue || {}).targetMissing; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.warning; text: qsTr("原位置或关联已失效，请核对场次、镜头与开始位置后保存。") }
                TextField { id: titleField; objectName: "soundTitle"; Layout.fillWidth: true; placeholderText: qsTr("声音名称"); Accessible.name: placeholderText; maximumLength: 200; onTextEdited: dialog.dirty = true }
                GridLayout {
                    columns: 4; Layout.fillWidth: true; columnSpacing: 10; rowSpacing: 8
                    Label { text: qsTr("类型") }
                    ComboBox { id: category; Layout.fillWidth: true; objectName: "soundCategory"; model: dialog.categories; textRole: "label"; Accessible.name: qsTr("声音类型"); onActivated: dialog.dirty = true }
                    Label { text: qsTr("语言范围") }
                    TextField { id: language; objectName: "soundLanguage"; Layout.fillWidth: true; placeholderText: qsTr("留空用于所有语言"); Accessible.name: qsTr("声音语言范围"); maximumLength: 80; onTextEdited: dialog.dirty = true }
                    Label { text: qsTr("场次") }
                    ComboBox { id: scene; objectName: "soundScene"; Layout.fillWidth: true; textRole: "title"; Accessible.name: qsTr("声音场次"); onActivated: { dialog.loadShots(""); dialog.dirty = true } }
                    Label { text: qsTr("镜头") }
                    ComboBox { id: shot; objectName: "soundShot"; Layout.fillWidth: true; textRole: "title"; Accessible.name: qsTr("声音镜头"); onActivated: dialog.dirty = true }
                    Label { text: qsTr("开始位置（秒）") }
                    TextField { id: position; objectName: "soundPosition"; Layout.fillWidth: true; Accessible.name: qsTr("声音开始位置秒"); onTextEdited: dialog.dirty = true }
                    Label { text: qsTr("音量倍数（0–4）") }
                    TextField { id: gain; objectName: "soundGain"; Layout.fillWidth: true; Accessible.name: qsTr("声音音量倍数"); onTextEdited: dialog.dirty = true }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondary; text: qsTr("位置从所选镜头、场次或本集开始计算。音量为 1 时保持原音量；试听候选播放原声音，混合试听应用以下设置。") }
                RowLayout {
                    CheckBox { id: muted; objectName: "soundMuted"; text: qsTr("静音"); onToggled: dialog.dirty = true }
                    CheckBox { id: duck; objectName: "soundDuck"; text: qsTr("避让对白"); onToggled: dialog.dirty = true }
                }
                Label { Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondary; text: qsTr("独立声音混音预览会读取已采用对白的实际电平，在对白时间范围内按侧链强度降低音乐／音效，前后过渡 20 毫秒；这是信号电平避让，不是语音识别。静音对白片段不会触发避让。") }
                Label { text: qsTr("声音设计"); font.pixelSize: 15; font.weight: Font.DemiBold }
                GridLayout {
                    Layout.fillWidth: true; columns: 2; rowSpacing: 8; columnSpacing: 10
                    TextField { id: mood; objectName: "soundMood"; Layout.fillWidth: true; placeholderText: qsTr("情绪，例如紧张、温暖"); Accessible.name: qsTr("声音情绪要求"); maximumLength: 4000; onTextEdited: dialog.dirty = true }
                    TextField { id: tempo; Layout.fillWidth: true; placeholderText: qsTr("节奏要求"); Accessible.name: placeholderText; maximumLength: 4000; onTextEdited: dialog.dirty = true }
                    TextField { id: intensity; Layout.fillWidth: true; placeholderText: qsTr("强弱变化要求"); Accessible.name: placeholderText; maximumLength: 4000; onTextEdited: dialog.dirty = true }
                    TextField { id: duration; Layout.fillWidth: true; placeholderText: qsTr("期望时长；实际片段在候选中调整"); Accessible.name: qsTr("声音期望时长"); maximumLength: 4000; onTextEdited: dialog.dirty = true }
                    TextField { id: usage; Layout.columnSpan: 2; Layout.fillWidth: true; placeholderText: qsTr("使用目的与其他要求"); Accessible.name: placeholderText; maximumLength: 4000; onTextEdited: dialog.dirty = true }
                }
                Flow {
                    Layout.fillWidth: true; spacing: 6
                    Button { objectName: "saveSoundCue"; primaryAction: true; text: qsTr("保存声音条目"); onClicked: dialog.save() }
                    Button { objectName: "openSoundCandidates"; text: qsTr("导入／管理候选…"); enabled: !!dialog.cueId && !dialog.dirty; onClicked: candidates.showLine(dialog.cueId) }
                    Button { objectName: "removeSoundCue"; text: qsTr("移除条目…"); enabled: !!dialog.cueId && !dialog.dirty; onClicked: removal.open() }
                }
            }
        }
        Label { Layout.fillWidth: true; wrapMode: Text.Wrap; textFormat: Text.PlainText; color: Theme.error; text: dialog.localError; visible: text.length > 0; Accessible.name: text }
        Flow {
            Layout.fillWidth: true; spacing: 6
            Button { objectName: "refreshSoundCue"; text: dialog.dirty ? qsTr("放弃修改并刷新") : qsTr("刷新"); enabled: !dialog.audio.busy; onClicked: dialog.load(dialog.cueId) }
            Button { objectName: "openSoundMix"; text: qsTr("混合试听与检查…"); enabled: !dialog.dirty && !dialog.audio.busy; onClicked: mix.showMix() }
            Button { text: qsTr("关闭"); onClicked: dialog.close() }
        }
    }
}
