# EmuOrbit Wii

Fonte do Dolphin Libretro e do adaptador Android usados no piloto local de Wii do
EmuOrbit 0.3.69, código 76. O submódulo [dolphin](dolphin) aponta para a revisão
`66244e60306b33616efd2026ed7f4a8ca9704d46`, também identificada no binário testado.
O código do adaptador está em [adapter](adapter). Os hashes do APK e dos
componentes do piloto estão no [registro do artefato](pilot-0.3.69.properties).

O Dolphin preserva as licenças por arquivo e os avisos das dependências. O
adaptador EmuOrbit desta publicação é distribuído sob GPL-2.0-or-later.
[Licenças do Dolphin](COPYING) · [Textos das licenças](LICENSES) ·
[Revisão upstream](https://github.com/libretro/dolphin/tree/66244e60306b33616efd2026ed7f4a8ca9704d46)

## Obter as fontes

```sh
git clone https://github.com/MateusSouzaAlves/EmuOrbit-wii.git
cd EmuOrbit-wii
git checkout wii-0.3.69-qa-source
git submodule update --init --recursive --depth 1
```

No Windows, use `git -c core.longpaths=true submodule update --init --recursive --depth 1`
em um caminho curto se o Git encontrar caminhos longos.

## Compilar o core ARM64

Com PowerShell 7, CMake 3.25 ou superior, Ninja e Android NDK
`29.0.14206865`, rode:

```powershell
./scripts/build-dolphin-android.ps1 -Ndk /caminho/para/ndk/29.0.14206865
```

A receita usa o alvo `dolphin_libretro` em modo Release, ARM64, API Android 21,
LTO e STL estática. A saída renomeada fica em
`build/dolphin-android/libemuorbit_dolphin.so`.
O piloto usou o ZIP do Buildbot do Libretro. A versão incorporada e os hashes
identificam o binário original. A compilação de fonte acima não é apresentada
como reprodução byte a byte desse binário.
[Configuração do core no Buildbot](https://github.com/libretro/dolphin/blob/66244e60306b33616efd2026ed7f4a8ca9704d46/.gitlab-ci.yml)

## Core com perfil do Homem-Aranha

Para compilar a variante com Web-Zip, aplique
[`patches/spider-man-web-zip.patch`](patches/spider-man-web-zip.patch) ao
submódulo fixado e execute a mesma receita ARM64.

```powershell
git -C dolphin apply --check ../patches/spider-man-web-zip.patch
git -C dolphin apply ../patches/spider-man-web-zip.patch
./scripts/build-dolphin-android.ps1 -Ndk /caminho/para/ndk/29.0.14206865
```

Use o adaptador deste commit, compilado pela receita de empacotamento abaixo,
e substitua o ELF do Buildbot pelo gerado a partir da fonte com o patch.
O perfil é selecionado pelo ID de disco europeu `R3SP52`. Segure **X** e
pressione **ZR** para o Web-Zip. A calibração do gesto foi orientada pelo
[perfil demonstrado no Dolphin](https://www.youtube.com/watch?v=8uq0Slv9mjI).

## Montar os arquivos usados pelo piloto

A receita de empacotamento do piloto roda no Windows com PowerShell 7, Python 3.9
ou superior, Git e o NDK 29 no SDK Android. Ela verifica o ZIP original, produz
`libemuorbit_dolphin.so` e compila o adaptador JNI com API Android 26. Também
gera o `sys.zip` e copia os avisos distribuídos no APK a partir da revisão fixa.

```powershell
./scripts/build-dolphin-qa.ps1 -DolphinSource ./dolphin `
    -LibretroArchive D:/caminho/dolphin_libretro_android.so.zip `
    -OutputDirectory ./build/pilot-package
```

O argumento `-AndroidSdk` aceita um SDK em outro caminho. O arquivo
[WiiNative.java](adapter/WiiNative.java) documenta as declarações JNI usadas pelo
adaptador. Este repositório contém a fonte do componente Wii, suas dependências
e os scripts de compilação e empacotamento.

## Adaptador da versão 0.3.75 (82)

Para esta versão mantenha o checkout desta revisão, sem voltar à tag do piloto.
O Dolphin continua na mesma revisão. O adaptador ativa CPU e GPU em paralelo
para RMGP01 e SB4P01 em velocidade normal, preservando o perfil de cada disco.
A apresentação em paisagem limita a altura da superfície de saída a 720 pixels.
As mensagens informativas do Dolphin ficam desativadas.

Após a compilação descrita acima, rode o strip do NDK 29.0.14206865 no adaptador
ARM64 para obter o binário de distribuição.

~~~powershell
& "$ndk/llvm-strip.exe" --strip-unneeded ./build/pilot-package/jni/arm64-v8a/libemuorbit_wii_session.so
~~~

Aqui, $ndk indica o diretório toolchains/llvm/prebuilt/windows-x86_64/bin do NDK.
SHA-256 esperado do adaptador após esse passo
`71fafa774763a768934cb24c8b15085852ec31a5c2de135b27c3f677a117ca43`.

## Preparação de efeitos do Wii no Android

Na GPU Xclipse 530, o primeiro desenho de um efeito pode causar uma pausa
mesmo quando o OpenGL já restaurou o programa do cache. O Dolphin antecipa
esse trabalho na abertura usando uma superfície temporária de 4 × 4.
Só usa programas prontos e confere os limites antes de cada desenho. O tempo
de um desenho já iniciado pode ultrapassar o prazo. A primeira visita a uma
cena ainda pode exigir compilação.

| Discos | Desenhos | Prazo |
| --- | ---: | ---: |
| `SB4P01` (Galaxy 2) | 160 | 3 s |
| `RMGP01`, `SF8P01`, `RMCP01`, `R3SP52`, `RPBP01`, `SNCP8P`, `RSBP01`, `R3RP8P`, `SOJP41`, `RSFP99` | 96 | 1,5 s |

Outros discos e GPUs continuam com o fluxo original. Os perfis do adaptador
permanecem independentes dessa seleção. O teste abaixo extrai a função do
patch e usa uma GPU simulada para conferir a seleção, o orçamento de desenhos,
as falhas de alocação e os programas pendentes. Requer Python 3 e C++20.

~~~powershell
python -B scripts/check-wii-warmup.py clang++
~~~

A partir deste commit com o submódulo limpo em `66244e60`, use o NDK e as
ferramentas indicadas acima. Aplique os dois patches uma vez.

~~~powershell
git -C dolphin apply --check ../patches/spider-man-web-zip.patch ../patches/wii-xclipse.patch
git -C dolphin apply ../patches/spider-man-web-zip.patch ../patches/wii-xclipse.patch
./scripts/build-dolphin-android.ps1 -Ndk /caminho/para/ndk/29.0.14206865
~~~

O SHA-256 do núcleo ARM64 qualificado após a remoção de símbolos é
`a2cf597c002a2f0e1b973c7f5d1f882121ff3f72ffde1a1089797f45237fdd61`.
O adaptador e os arquivos Sys continuam os da versão 0.3.75. Para empacotar,
use a receita do adaptador e substitua o núcleo do Buildbot pela saída de
`build-dolphin-android.ps1`. Para comparar duas versões no aparelho, preencha
o cache antes de medir, repita os mesmos movimentos e inverta a ordem dos testes.
Meça separadamente a primeira abertura, a reabertura e os intervalos entre quadros.
Confira também restauração de estado, áudio e o perfil de movimento de cada disco.

## Consulta de rede do Wii no Android Libretro

Para a variante seguinte à 0.3.77, use esta revisão do repositório e o
submódulo limpo em `66244e60`. O adaptador carrega a biblioteca pela API
Libretro. A ponte Java do aplicativo Android independente do Dolphin fica
sem inicialização nesse processo. O [patch de rede](patches/wii-android-network.patch)
usa a interface de reserva do próprio Dolphin nas consultas de endereço e
rota do IOS. A seleção é restrita a Android com Libretro. Os demais alvos
continuam consultando a interface do sistema como antes.

~~~powershell
$patches = @('../patches/spider-man-web-zip.patch', '../patches/wii-xclipse.patch', '../patches/wii-android-network.patch')
git -C dolphin apply --check @patches
git -C dolphin apply @patches
./scripts/build-dolphin-android.ps1 -Ndk /caminho/para/ndk/29.0.14206865
~~~

Na receita de empacotamento, use o adaptador e os dados Sys da 0.3.75 e
substitua o núcleo pelo ELF gerado acima. O SHA-256 do núcleo ARM64 testado
após a remoção dos símbolos é
`d44f13858f486af737d003cc1ddc99488edd7dd895cbe93da3e9cf0a46e307c6`.

O [diagnóstico](scripts/check-wii-network.py) gera um programa de Wii
independente de jogos. Em um frontend de teste, abra o DOL e execute
`retro_run` até a palavra em MEM1 no deslocamento `0x100200` valer
`0x57494901` em big-endian. Interrompa o teste se não concluir em 240
quadros. Salve os primeiros `0x100300` bytes retornados por
`retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM)` em `mem1.bin`. Use apenas
a sessão do diagnóstico para essa captura.

~~~powershell
python -B scripts/check-wii-network.py --dol network.dol
# Execute network.dol e capture a MEM1 como descrito acima.
python -B scripts/check-wii-network.py --mem1 mem1.bin
~~~

O programa abre `/dev/net/ip/top`, consulta `IOCTL_SO_GETHOSTID` e as
opções `0x4003` e `0x4006`, depois fecha o dispositivo. O verificador
confere os retornos, o endereço `10.0.1.30/24`, o broadcast `10.0.1.255`
e a rota via `10.0.1.1`. O teste funciona sem permissão de internet.

## Perfis do adaptador para a revisão do teste interno 85

O primeiro AAB local de teste 85 corresponde à [revisão anterior](https://github.com/MateusSouzaAlves/EmuOrbit-wii/tree/e0483834f217514ac300adefefde1f5df4459a63).
Nesta revisão, o adaptador habilita CPU e GPU em paralelo para os discos
europeus RPBP01, SF8P01 e SOJP41. Pokémon mantém o controle vertical e o
clock emulado em 80%, Donkey Kong mantém o controle de lado e Rayman
mantém o controle clássico. Os dois Galaxy conservam seus perfis.
O núcleo, os dados Sys e o formato dos estados permanecem os mesmos.

Para gerar somente a ponte, abra o PowerShell 7 na raiz desta revisão com
o submódulo dolphin inicializado e ANDROID_SDK_ROOT definido. Use o NDK
29.0.14206865 para Windows e o cabeçalho do submódulo fixado.

~~~powershell
$bin = "$env:ANDROID_SDK_ROOT/ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin"
$out = "./build/adapter/libemuorbit_wii_session.so"
New-Item -ItemType Directory -Force ./build/adapter | Out-Null
& "$bin/clang++.exe" --target=aarch64-linux-android26 -std=c++17 -O2 -fPIC -shared -static-libstdc++ '-Wl,-z,max-page-size=16384' -Wall -Wextra -Idolphin/Externals/libretro-common/include ./adapter/dolphin_session.cpp -o $out -lEGL -lGLESv3 -llog -landroid -ldl
if ($LASTEXITCODE) { throw "Falha ao compilar" }
& "$bin/llvm-strip.exe" --strip-unneeded $out
if ($LASTEXITCODE) { throw "Falha ao remover símbolos" }
Get-FileHash -Algorithm SHA256 $out
~~~

O SHA-256 esperado é
`8fd32cff206d2da32c5430add20d3de8ef40a01ede76e41e383b5a08c8d158d8`.
Para recompilar o Dolphin, aplique os três patches descritos na seção
de consulta de rede. A montagem dos dados Sys continua a do piloto.

## Leitura gráfica do Wii na versão 0.3.79 (86)

Nesta revisão, parta do submódulo limpo em
`66244e60306b33616efd2026ed7f4a8ca9704d46`. Use o adaptador da revisão
85 descrito acima. Aplique o conjunto completo uma única vez e compile
com a mesma receita ARM64 e o NDK 29.

~~~powershell
$patches = @('../patches/spider-man-web-zip.patch', '../patches/wii-xclipse.patch', '../patches/wii-android-network.patch', '../patches/wii-xclipse-readback.patch')
git -C dolphin apply --check @patches
if ($LASTEXITCODE) { throw "Verifique a revisão e a árvore do Dolphin" }
git -C dolphin apply @patches
if ($LASTEXITCODE) { throw "Falha ao aplicar os patches" }
./scripts/build-dolphin-android.ps1 -Ndk /caminho/para/ndk/29.0.14206865
~~~

Em OpenGL ES com ANGLE na Xclipse 530, o driver rejeitou a leitura de
pixels em buffers mapeados permanentemente. O patch usa o mapeamento
sob demanda do Dolphin para leituras de cor e profundidade. Preserva o
envio de texturas à GPU e as demais combinações de plataforma e driver.
O teste de seleção usa o arquivo real do submódulo e renderizadores
simulados. Execute na raiz com Python 3, Git e um compilador C++20.

~~~powershell
python -B scripts/check-wii-readback.py clang++
python -B scripts/check-wii-warmup.py clang++
~~~

O núcleo ARM64 testado no aparelho teve SHA-256
`9be850ef632ec8711218c8b368ce22b950bcd0dbdf54255a5e462601119b722b`.
O build de validação recompilou OGLTexture.cpp e refez a ligação com
ThinLTO. Uma compilação limpa pode gerar outro hash.
