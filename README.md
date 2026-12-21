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

## Preparação gráfica de Super Mario Galaxy 2 no Android

A variante para o disco europeu `SB4P01` com GPU Xclipse 530 antecipa o primeiro
desenho dos efeitos em cache logo após a inicialização do OpenGL. O alvo de
desenho é uma superfície temporária de 4 × 4. O núcleo só usa programas prontos
e interrompe o preparo antes do próximo desenho quando alcança três segundos
ou 160 estados. A primeira visita a uma cena ainda pode exigir compilação.

A partir deste commit com o submódulo limpo em `66244e60`, use o NDK e as
ferramentas indicadas acima. Aplique os dois patches uma vez.

~~~powershell
git -C dolphin apply --check ../patches/spider-man-web-zip.patch ../patches/galaxy2-xclipse.patch
git -C dolphin apply ../patches/spider-man-web-zip.patch ../patches/galaxy2-xclipse.patch
./scripts/build-dolphin-android.ps1 -Ndk /caminho/para/ndk/29.0.14206865
~~~

O SHA-256 do núcleo ARM64 qualificado após a remoção de símbolos é
`ddf574349273e6bdd6aa7963914de2e4895d8d34e975131b77cc65483e8352cd`.
O adaptador e os arquivos Sys continuam os da versão 0.3.75. Para empacotar,
use a receita do adaptador e substitua o núcleo do Buildbot pela saída de
`build-dolphin-android.ps1`. A verificação de regressões compara a primeira
passagem sem cache com a reabertura da mesma cena usando os mesmos movimentos.
Confira também restauração de estado, áudio e o perfil de movimento de cada disco.
