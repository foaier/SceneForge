# C2PA Tool 0.29.1

来源：https://github.com/contentauth/c2patool/releases/tag/v0.29.1

官方 Windows ZIP SHA-256：`3cbcdd94b351df5024b6a36c9569624ce7d45ea730f7fbb024f4ea0f7ff1d93e`

可执行文件 SHA-256：`83977351b9fb8c2ff662efca60e316bf7e69ffd547a721103c0c252cd69a6b51`

包含 c2pa-rs 0.92.0。工具按 Apache-2.0 或 MIT 双重许可证提供；随包保留两份许可与官方 SBOM。SBOM SHA-256：`6c587cf0c5d0f2978cb8e1abb16753140361ef68ac8737c70c12c3cbaa8a22ed`。最终分发还须按 SBOM 保留第三方许可要求。

SceneForge 仅运行固定摘要的独立工具，采用专用临时配置：禁止网络主机、重定向、远程凭证读取和在线 OCSP；不继承 C2PA 环境设置。不下载信任列表，不宣称在线证书撤销状态已核实。签名、文件绑定、证书信任与内容真实性分别显示。主进程限制时间和输出大小，取消时终止进程。
