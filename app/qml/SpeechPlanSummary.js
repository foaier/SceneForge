.pragma library

function summary(plan) {
    if (!plan || !plan.segments) return "未设置逐句朗读控制，使用普通朗读。"
    var lines = ["音高 " + plan.pitch + "；句前停顿 " + plan.pauseBeforeMs + " 毫秒"]
    for (var i = 0; i < plan.segments.length; ++i) {
        var segment = plan.segments[i]
        lines.push("片段 " + (i + 1) + "：" + segment.text
            + (segment.spokenText ? "\n替代读法：" + segment.spokenText : "")
            + "\n" + (segment.emphasis ? "强调；" : "普通；") + "段后停顿 " + segment.pauseAfterMs + " 毫秒")
    }
    return lines.join("\n")
}
