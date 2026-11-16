import QtQuick
import QtWebEngine
import io.gabriels.cald3.services
Window {
    width: 400; height: 300; visible: true
    property alias view: probe
    WebContent { id: content }
    WebEngineView {
        id: probe
        anchors.fill: parent
        profile: content.profile
        url: "cald://native/linux.html"
        onLoadingChanged: (info) => {
            if (info.status !== WebEngineLoadingInfo.LoadSucceededStatus)
                return;
            runJavaScript(`
                document.title = 'probe';
                document.addEventListener('securitypolicyviolation', e => {
                    document.title += '|' + e.blockedURI;
                });
                for (const src of ['file:///etc/hostname', 'data:image/png;base64,AA==',
                                   'http://127.0.0.1:9/x.png', 'https://127.0.0.1:9/x.png']) {
                    const image = document.createElement('img');
                    image.src = src;
                    document.body.appendChild(image);
                }
                try { new WebSocket('ws://127.0.0.1:9/'); } catch (e) {}
                try { new WebSocket('wss://127.0.0.1:9/'); } catch (e) {}
                fetch('http://127.0.0.1:9/f').catch(() => {});
            `);
        }
    }
}
