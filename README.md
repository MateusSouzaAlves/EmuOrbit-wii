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
