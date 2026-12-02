.pragma library

// 焦点链包含隐藏或禁用项，必须跳过；否则 Tab 会把焦点交给不可操作的按钮。
function advance(item, forward) {
    var next = item.nextItemInFocusChain(forward)
    while (next && next !== item) {
        if (next.visible && next.enabled && next.activeFocusOnTab) {
            next.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
            return
        }
        next = next.nextItemInFocusChain(forward)
    }
}

// 由内向外滚动所有裁剪容器，使键盘焦点始终可见；不改变当前选择或正文。
function reveal(item) {
    if (!item || !item.visible) return
    for (var viewport = item.parent; viewport; viewport = viewport.parent) {
        if (typeof viewport.contentY !== "number" || !viewport.contentItem
                || typeof viewport.contentHeight !== "number") continue
        var point = item.mapToItem(viewport.contentItem, 0, 0)
        var top = point.y
        var bottom = top + item.height
        // 长文本框仅滚动到当前光标，避免把输入位置藏在容器外。
        if (item.height > viewport.height && item.cursorRectangle) {
            top += item.cursorRectangle.y
            bottom = top + item.cursorRectangle.height
        }
        var offset = viewport.contentY
        if (top < offset) offset = top
        else if (bottom > offset + viewport.height) offset = bottom - viewport.height
        viewport.contentY = Math.max(0, Math.min(offset,
                                               viewport.contentHeight - viewport.height))
    }
}
