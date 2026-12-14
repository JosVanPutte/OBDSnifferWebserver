const char helpHtml[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="nl">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>OBD / CAN PID Naslagwerk</title>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background: #f0f2f5; padding: 30px; color: #333; }
        .container { max-width: 900px; background: white; padding: 30px; border-radius: 12px; box-shadow: 0 4px 20px rgba(0,0,0,0.08); margin: auto; }
        h1, h2 { margin-top: 0; color: #222; }
        h2 { margin-top: 28px; font-size: 1.15em; border-bottom: 2px solid #f0f2f5; padding-bottom: 8px; }
        table { width: 100%; border-collapse: collapse; margin-top: 12px; font-size: 0.92em; }
        th, td { text-align: left; padding: 10px 12px; border-bottom: 1px solid #e6e8eb; }
        th { background: #f8f9fa; font-weight: 600; }
        tr.preset { cursor: pointer; transition: background 0.15s; }
        tr.preset:hover { background: #eef6ff; }
        code { background: #f4f5f7; padding: 2px 6px; border-radius: 4px; font-size: 0.9em; }
        .note { font-size: 0.88em; color: #555; margin-top: 8px; }
    </style>
</head>
<body>
<div class="container">
    <h1>OBD-II &amp; CAN PID Naslagwerk</h1>
    <p class="note">Klik op een regel om de waarden direct als startpunt in <code>/config.html</code> te openen. Controleer bij merkspecifieke of multi-frame waarden altijd de exacte offset op jouw auto.</p>

    <h2>Standaard OBD-II (Mode 01, Req ID <code>0x7DF</code>, 500 kbps)</h2>
    <table>
        <thead>
            <tr>
                <th>Parameter</th>
                <th>PID</th>
                <th>Offset</th>
                <th>Type / Endian</th>
                <th>Min</th>
                <th>Factor</th>
            </tr>
        </thead>
        <tbody>
            <tr class="preset" data-url="/config.html?name=Koelwatertemp&req_id=0x7DF&mode=01&code=0x05&offset=3&datatype=byte&bits=8&endian=big&min=-40&max_value=130&factor=1">
                <td>Koelwatertemperatuur</td>
                <td><code>0x05</code></td>
                <td><code>3</code></td>
                <td>Byte / Big</td>
                <td><code>-40</code></td>
                <td><code>1</code></td>
            </tr>
            <tr class="preset" data-url="/config.html?name=Toerental&req_id=0x7DF&mode=01&code=0x0C&offset=3&datatype=word&bits=16&endian=big&min=0&max_value=8000&factor=0.25">
                <td>Toerental (RPM)</td>
                <td><code>0x0C</code></td>
                <td><code>3</code></td>
                <td>Word / Big</td>
                <td><code>0</code></td>
                <td><code>0.25</code></td>
            </tr>
            <tr class="preset" data-url="/config.html?name=Snelheid&req_id=0x7DF&mode=01&code=0x0D&offset=3&datatype=byte&bits=8&endian=big&min=0&max_value=250&factor=1">
                <td>Snelheid (km/u)</td>
                <td><code>0x0D</code></td>
                <td><code>3</code></td>
                <td>Byte / Big</td>
                <td><code>0</code></td>
                <td><code>1</code></td>
            </tr>
            <tr class="preset" data-url="/config.html?name=Accuspanning&req_id=0x7DF&mode=01&code=0x42&offset=3&datatype=word&bits=16&endian=big&min=0&max_value=18&factor=0.001">
                <td>Accuspanning (V)</td>
                <td><code>0x42</code></td>
                <td><code>3</code></td>
                <td>Word / Big</td>
                <td><code>0</code></td>
                <td><code>0.001</code></td>
            </tr>
        </tbody>
    </table>

    <h2>Merk- &amp; modelafhankelijk (UDS / Directe CAN)</h2>
    <table>
        <thead>
            <tr>
                <th>Voertuig / Signaal</th>
                <th>Req ID / Mode</th>
                <th>Code</th>
                <th>Offset</th>
                <th>Type / Endian</th>
                <th>Min</th>
                <th>Factor</th>
            </tr>
        </thead>
        <tbody>
            <tr class="preset" data-url="/config.html?name=Kona%20SOC%20Display&req_id=0x7E4&mode=22&code=0x0105&offset=6&datatype=byte&bits=8&endian=big&min=0&max_value=100&factor=0.5">
                <td>Hyundai Kona EV — SOC Display (ISO-TP <code>0x24</code>)</td>
                <td><code>0x7E4</code> / <code>22</code></td>
                <td><code>0x0105</code></td>
                <td><code>6</code></td>
                <td>Byte / Big</td>
                <td><code>0</code></td>
                <td><code>0.5</code></td>
            </tr>
            <tr class="preset" data-url="/config.html?name=Kona%20SOC%20BMS&req_id=0x7E4&mode=22&code=0x0101&offset=1&datatype=byte&bits=8&endian=big&min=0&max_value=100&factor=0.5">
                <td>Hyundai Kona EV — SOC BMS (ISO-TP <code>0x21</code>)</td>
                <td><code>0x7E4</code> / <code>22</code></td>
                <td><code>0x0101</code></td>
                <td><code>1</code></td>
                <td>Byte / Big</td>
                <td><code>0</code></td>
                <td><code>0.5</code></td>
            </tr>
            <tr class="preset" data-url="/config.html?name=BMW%20E60%20PT-CAN%20Temp&req_id=0x7DF&mode=01&code=0x1D0&offset=0&datatype=byte&bits=8&endian=big&min=-48&max_value=130&factor=1">
                <td>BMW E60 — PT-CAN passief ID (<code>0x1D0</code>, offset <code>0</code>, min <code>-48</code>)</td>
                <td>PT-CAN</td>
                <td><code>0x1D0</code></td>
                <td><code>0</code></td>
                <td>Byte / Big</td>
                <td><code>-48</code></td>
                <td><code>1</code></td>
            </tr>
        </tbody>
    </table>
</div>

<script>
    document.querySelectorAll('tr.preset').forEach(row => {
        row.addEventListener('click', () => {
            window.location.href = row.dataset.url;
        });
    });
</script>
</body>
</html>
)rawliteral";