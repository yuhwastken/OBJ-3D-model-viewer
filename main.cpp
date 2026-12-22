#include <QApplication>
#include <QMainWindow>
#include <QWidget>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QComboBox>
#include <QSlider>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QRadioButton>
#include <QButtonGroup>
#include <QScrollArea>
#include <QLabel>
#include <QMessageBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QTimer>
#include <QSurfaceFormat>
#include <QColor>
#include <QColorDialog>
#include <QSplitter>
#include <QStyle>
#include <QStyleFactory>
#include <QPalette>
#include <QStringList>

#include <QVTKOpenGLNativeWidget.h>
#include <vtkProperty.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkSmartPointer.h>
#include <vtkAxesActor.h>
#include <vtkOrientationMarkerWidget.h>
#include <vtkOBJReader.h>
#include <vtkPNGReader.h>
#include <vtkTexture.h>
#include <vtkPlane.h>
#include <vtkClipPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkActor.h>
#include <vtkRenderer.h>
#include <vtkInteractorStyleTrackballCamera.h>
#include <vtkPolyData.h>
#include <vtkPointData.h>

#include "serial_input/serialib.h"

#include <cstdlib>
#include <cmath>
#include <cstring>
#include <vector>

#define PI 3.1415926535

struct TransRot {
    float roll = 0;
    float pitch = 0;
    float yaw = 0;
    float tof = 0;
};

struct SceneObject {
    QString fileName;
    vtkSmartPointer<vtkOBJReader> objReader;
    vtkSmartPointer<vtkPNGReader> pngReader;
    vtkSmartPointer<vtkTexture> texture;
    vtkSmartPointer<vtkClipPolyData> clipper;
    vtkSmartPointer<vtkPolyDataMapper> mapper;
    vtkSmartPointer<vtkActor> actor;
    bool isClipped = true;
    bool showWhenUnclipped = true;
    bool isTextured = false;
    QColor color;
};

//tự động thêm màu cho vật không có texture
static QColor partColor(int index) {
    static const char *palette[] = {
        "#4e9af1", "#f28e2b", "#59c36a", "#e15759", "#b07ae8",
        "#f2cf3b", "#3fc7c2", "#ff7eb6", "#a0785a", "#c2d94c"
    };
    const int count = static_cast<int>(sizeof(palette) / sizeof(palette[0]));
    if (index < count) return QColor(palette[index]);
    return QColor::fromHsv((index * 137) % 360, 160, 230);
}

//mặt ngoài sáng, mặt trong tối
static void applyPartColor(vtkActor *actor, const QColor &color) {
    actor->GetProperty()->SetColor(color.redF(), color.greenF(), color.blueF());
    actor->GetProperty()->SetSpecular(0.25);
    actor->GetProperty()->SetSpecularPower(20.0);

    const QColor inner = color.darker(165);
    auto back = vtkSmartPointer<vtkProperty>::New();
    back->SetColor(inner.redF(), inner.greenF(), inner.blueF());
    actor->SetBackfaceProperty(back);
}

static void setSwatchColor(QPushButton *button, const QColor &color) {
    button->setStyleSheet(QString(
                              "QPushButton { background: %1; border: 1px solid #d0d4dc; border-radius: 4px; padding: 0; }"
                              "QPushButton:hover { border: 2px solid white; }").arg(color.name()));
}

bool String_To_TransRot(const char st[], TransRot &transrot) {
    int i = 0;
    int acc_idx = 0;
    float acc[4] = {0, 0, 0, 0};
    int temp_idx = 0;
    char temp[32];

    while (st[i] != '\0' && st[i] != '\n' && st[i] != '\r') {
        if (st[i] == ',') {
            temp[temp_idx] = '\0';
            if (acc_idx < 4) {
                acc[acc_idx++] = std::atof(temp);
            }
            temp_idx = 0;
        } else {
            if (temp_idx < 31) {
                temp[temp_idx++] = st[i];
            }
        }
        i++;
    }

    if (temp_idx > 0 && acc_idx < 4) {
        temp[temp_idx] = '\0';
        acc[acc_idx++] = std::atof(temp);
    }

    if (acc_idx == 4) {
        transrot.roll = acc[0];
        transrot.pitch = acc[1];
        transrot.yaw = acc[2];
        transrot.tof = (acc[3] > 1000 || acc[3] == -1) ? 0 : acc[3];
        return true;
    }
    return false;
}

class SlicerMainWindow : public QMainWindow {
public:
    SlicerMainWindow(QWidget *parent = nullptr) : QMainWindow(parent) {
        setWindowTitle("3D Model Cross-Section Slicer");
        resize(1360, 820);

        auto *splitter = new QSplitter(Qt::Horizontal, this);
        splitter->setChildrenCollapsible(false);

        // VTK section
        vtkWidget = new QVTKOpenGLNativeWidget(this);
        splitter->addWidget(vtkWidget);

        // sidebar section to control params
        auto *controlPanel = new QWidget(this);
        controlPanel->setMinimumWidth(340);
        auto *panelLayout = new QVBoxLayout(controlPanel);
        panelLayout->setContentsMargins(10, 10, 10, 10);
        panelLayout->setSpacing(12);

        // serial port control
        auto *serialGroup = new QGroupBox("Serial Connection",this);
        auto *serialLayout = new QVBoxLayout(serialGroup);

        auto *portRow = new QHBoxLayout();
        portCombo = new QComboBox(this);
        auto *refreshPortsBtn = new QPushButton("Refresh",this);
        refreshPortsBtn->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
        refreshPortsBtn->setToolTip("Scan for serial ports again");
        portRow->addWidget(portCombo, 1);
        portRow->addWidget(refreshPortsBtn);

        connectBtn = new QPushButton("Connect",this);
        connectBtn->setObjectName("primary");
        statusLabel = new QLabel(this);
        statusLabel->setWordWrap(true);
        setStatus("Disconnected", "#9aa3b2");

        serialLayout->addLayout(portRow);
        serialLayout->addWidget(connectBtn);
        serialLayout->addWidget(statusLabel);
        panelLayout->addWidget(serialGroup);

        // clipping plane and height offset
        auto *planeGroup = new QGroupBox("Clipping Plane", this);
        auto *planeLayout = new QVBoxLayout(planeGroup);

        auto *offsetHeader = new QHBoxLayout();
        offsetHeader->addWidget(new QLabel("Height offset", this));
        offsetHeader->addStretch();
        offsetSpin = new QDoubleSpinBox(this);
        offsetSpin->setRange(-25.0, 25.0);
        offsetSpin->setSingleStep(0.05);
        offsetSpin->setDecimals(2);
        offsetSpin->setValue(offset);
        offsetSpin->setMinimumWidth(100);
        offsetHeader->addWidget(offsetSpin);

        offsetSlider = new QSlider(Qt::Horizontal, this);
        offsetSlider->setRange(-500, 500);
        offsetSlider->setValue(static_cast<int>(offset * 20.0f));

        // change tof sensivity for big object
        auto *sensHeader = new QHBoxLayout();
        sensHeader->addWidget(new QLabel("ToF sensitivity", this));
        sensHeader->addStretch();
        auto *sensValue = new QLabel(QString::number(tofSensitivity, 'f', 3), this);
        sensHeader->addWidget(sensValue);

        auto *sensSlider = new QSlider(Qt::Horizontal, this);
        sensSlider->setRange(1, 100);   // 0.001 to 0.100
        sensSlider->setValue(static_cast<int>(std::round(tofSensitivity * 1000.0f)));
        sensSlider->setToolTip("How far the plane moves when the sensor height changes (default 0.020)");

        connect(sensSlider, &QSlider::valueChanged, this, [this, sensValue](int val) {
            tofSensitivity = val / 1000.0f;
            sensValue->setText(QString::number(tofSensitivity, 'f', 3));
            // rescale the last reading so the plane moves immediately
            if (filter_height != -1000.00f) {
                raw_filtered_height = filter_height * tofSensitivity;
                applyHeightOffset(offset);
            }
        });

        auto *planeButtons = new QHBoxLayout();
        auto *resetBtn = new QPushButton("Reset Plane", this);
        resetBtn->setToolTip("Level the clipping plane and clear the sensor height filter");
        auto *calibrateBtn = new QPushButton("Zero Height", this);
        calibrateBtn->setToolTip("Treat the current sensor height as zero");
        planeButtons->addWidget(resetBtn);
        planeButtons->addWidget(calibrateBtn);

        planeLayout->addLayout(offsetHeader);
        planeLayout->addWidget(offsetSlider);
        planeLayout->addLayout(sensHeader);
        planeLayout->addWidget(sensSlider);
        planeLayout->addLayout(planeButtons);
        panelLayout->addWidget(planeGroup);

        // import multiple objects, .obj file must has same name with .png
        auto *objectsGroup = new QGroupBox("3D Objects",this);
        auto *objectsLayout = new QVBoxLayout(objectsGroup);

        auto *importMultiBtn = new QPushButton("Import OBJ Models...",this);
        importMultiBtn->setObjectName("primary");
        importMultiBtn->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
        importMultiBtn->setToolTip("A PNG with the same name as the OBJ is used as its texture (Ctrl+O)");
        importMultiBtn->setShortcut(QKeySequence::Open);
        objectsLayout->addWidget(importMultiBtn);

        auto *actionRow = new QHBoxLayout();
        auto *fitViewBtn = new QPushButton("Fit View",this);
        fitViewBtn->setToolTip("Center the camera on the visible models");
        auto *clearAllBtn = new QPushButton("Clear All",this);
        actionRow->addWidget(fitViewBtn);
        actionRow->addWidget(clearAllBtn);
        objectsLayout->addLayout(actionRow);

        selectAllCheck = new QCheckBox("Select all (clip every part)", this);
        selectAllCheck->setEnabled(false);
        objectsLayout->addWidget(selectAllCheck);
        connect(selectAllCheck, &QCheckBox::clicked, this, [this]() {
            // uncheck and check all
            bool allChecked = true;
            for (auto *check : clipChecks) allChecked = allChecked && check->isChecked();
            for (auto *check : clipChecks) check->setChecked(!allChecked);
            updateSelectAll();
        });

        emptyHint = new QLabel("No models loaded yet.\nClick \"Import OBJ Models...\" to begin.", this);
        emptyHint->setAlignment(Qt::AlignCenter);
        emptyHint->setWordWrap(true);
        emptyHint->setStyleSheet("color: #8b93a3; padding: 24px;");
        objectsLayout->addWidget(emptyHint);

        auto *scrollArea = new QScrollArea(this);
        scrollArea->setWidgetResizable(true);
        scrollArea->setFrameShape(QFrame::NoFrame);
        objectListContainer = new QWidget(this);
        objectListLayout = new QVBoxLayout(objectListContainer);
        objectListLayout->setContentsMargins(0, 0, 0, 0);
        objectListLayout->setAlignment(Qt::AlignTop);
        scrollArea->setWidget(objectListContainer);

        objectsLayout->addWidget(scrollArea, 1);
        panelLayout->addWidget(objectsGroup, /*stretch=*/1);

        splitter->addWidget(controlPanel);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 0);
        splitter->setSizes({1000, 360});
        setCentralWidget(splitter);

        // vtk section init
        renderWindow = vtkSmartPointer<vtkGenericOpenGLRenderWindow>::New();
        vtkWidget->setRenderWindow(renderWindow);

        plane = vtkSmartPointer<vtkPlane>::New();
        plane->SetOrigin(0.0,0.0,0.0);
        plane->SetNormal(0.0,-1.0,0.0);

        renderer = vtkSmartPointer<vtkRenderer>::New();
        renderer->SetBackground(0.08,0.09,0.11);
        renderer->SetBackground2(0.22,0.25,0.31);
        renderer->GradientBackgroundOn();
        renderWindow->AddRenderer(renderer);

        auto style = vtkSmartPointer<vtkInteractorStyleTrackballCamera>::New();
        vtkWidget->interactor()->SetInteractorStyle(style);

        auto axes = vtkSmartPointer<vtkAxesActor>::New();
        axes->SetTotalLength(1.0,1.0,1.0);

        axesWidget = vtkSmartPointer<vtkOrientationMarkerWidget>::New();
        axesWidget->SetOrientationMarker(axes);
        axesWidget->SetInteractor(vtkWidget->interactor());
        axesWidget->SetViewport(0.0,0.0,0.15,0.15);
        axesWidget->SetEnabled(1);
        axesWidget->InteractiveOff();


        // serial port connect
        refreshSerialPorts();
        // function connect is QObject::connect maybe

        // gọi hàm refreshSerialPorts()
        connect(refreshPortsBtn, &QPushButton::clicked, this, &SlicerMainWindow::refreshSerialPorts);

        connect(fitViewBtn, &QPushButton::clicked, this, [this]() {
            renderer->ResetCamera();
            renderWindow->Render();
        });

        // nút xác nhận kết nối với cổng được chọn
        connect(connectBtn, &QPushButton::clicked, this, [this]() {
            if (serial.isDeviceOpen()) {
                serial.closeDevice();
                connectBtn->setText("Connect");
                setStatus("Disconnected", "#9aa3b2");
                return;
            }

            QString portName = portCombo->currentData().toString();
            if (portName.isEmpty()) {
                setStatus("No port selected", "#f2cf3b");
                return;
            }

            char errorOpening = serial.openDevice(portName.toUtf8().constData(), 115200);
            if (errorOpening == 1) {
                serial.flushReceiver();
                connectBtn->setText("Disconnect");
                setStatus(QString("Connected (%1)").arg(portName), "#59c36a");
            } else {
                setStatus(QString("Failed (%1)").arg(portName), "#e15759");
            }
        });

        // thay đổi height offset thông qua hàm applyHeightOffset()
        connect(offsetSlider, &QSlider::valueChanged, this, [this](int val) {
            float newOffset = val / 20.0f;
            offsetSpin->blockSignals(true);
            offsetSpin->setValue(newOffset);
            offsetSpin->blockSignals(false);
            applyHeightOffset(newOffset);
        });

        // slider kết nối với spinbox
        connect(offsetSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double val) {
            float newOffset = static_cast<float>(val);
            offsetSlider->blockSignals(true);
            offsetSlider->setValue(static_cast<int>(std::round(newOffset * 20.0f)));
            offsetSlider->blockSignals(false);
            applyHeightOffset(newOffset);
        });

        // nút reset params của sensors
        connect(resetBtn, &QPushButton::clicked, this, [this]() {
            raw_filtered_height = 0.0f;
            filter_height = -1000.00f;
            cur_roll = 0.0f;
            cur_pitch = 0.0f;
            cur_height = offset;
            plane->SetOrigin(0.0, cur_height, 0.0);
            plane->SetNormal(0.0, 1.0, 0.0);
            renderWindow->Render();
        });

        // chuyển độ cao hiện tại thành 0
        connect(calibrateBtn, &QPushButton::clicked, this, [this]() {
            float zeroedOffset = -raw_filtered_height;
            offsetSpin->setValue(zeroedOffset);
        });

        // nút gọi hàm importMultipleModels()
        connect(importMultiBtn, &QPushButton::clicked, this, &SlicerMainWindow::importMultipleModels);

        //xoá các models khỏi lần chạy hiện tại
        connect(clearAllBtn, &QPushButton::clicked, this, [this]() {
            for (auto &obj : sceneObjects) {
                renderer->RemoveActor(obj.actor);
            }
            sceneObjects.clear();
            clipChecks.clear();
            updateSelectAll();
            nextColorIndex = 0;
            emptyHint->setVisible(true);

            QLayoutItem *item = nullptr;
            while ((item = objectListLayout->takeAt(0)) != nullptr) {
                if (item->widget()) item->widget()->deleteLater();
                delete item;
            }
            renderWindow->Render();
        });

        auto *timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, &SlicerMainWindow::updateFromSerial);
        timer->start(16);
    }

    ~SlicerMainWindow() override {
        serial.closeDevice();
    }

private:
    void setStatus(const QString &text, const char *color) {
        statusLabel->setText(QString::fromUtf8("\u25CF  ") + text);
        statusLabel->setStyleSheet(QString("color: %1;").arg(color));
    }

    // checked = all parts clipped, partial = some, unchecked = none
    void updateSelectAll() {
        size_t checked = 0;
        for (auto *check : clipChecks) checked += check->isChecked() ? 1 : 0;

        selectAllCheck->setEnabled(!clipChecks.empty());
        if (checked == 0) selectAllCheck->setCheckState(Qt::Unchecked);
        else if (checked == clipChecks.size()) selectAllCheck->setCheckState(Qt::Checked);
        else selectAllCheck->setCheckState(Qt::PartiallyChecked);
    }

    void refreshSerialPorts() {
        // portCombo là combobox để chọn các cổng phần mềm đọc được
        QString previousPort = portCombo->currentData().toString();
        portCombo->clear();

        // các cổng trong windows có tên là cổng COM<i>
        // tạo biến "probe" có class serialib để kết nối với cổng COM, baudrate 115200

        // trong linux, các cổng usb được hiển thị dưới dạng folder /dev/ttyUSB<i>, sử dụng Qt đọc trực tiếp tín hiệu

#if defined(_WIN32) || defined(_WIN64)
        for (int i = 1; i <= 32; ++i) {
            QString portName = QString("COM%1").arg(i);
            QString devicePath = QString("\\\\.\\COM%1").arg(i);
            serialib probe;
            if (probe.openDevice(devicePath.toUtf8().constData(), 115200) == 1) {
                probe.closeDevice();
                portCombo->addItem(portName, devicePath);
            }
        }
#else
        QDir devDir("/dev");
        const QStringList entries = devDir.entryList(
            QStringList() << "ttyUSB*" << "ttyACM*",
            QDir::System | QDir::Files,
            QDir::Name
            );
        for (const QString &entry : entries) {
            QString fullPath = "/dev/" + entry;
            portCombo->addItem(fullPath, fullPath);
        }
#endif

        if (portCombo->count() == 0) {
            portCombo->addItem("No serial ports found", "");
        } else if (!previousPort.isEmpty()) {
            int idx = portCombo->findData(previousPort);
            if (idx >= 0) portCombo->setCurrentIndex(idx);
        }
    }

    // thủ tục thực thi việc thay đổi giá trị height offset
    void applyHeightOffset(float newOffset) {
        offset = newOffset;
        cur_height = raw_filtered_height + offset;
        plane->SetOrigin(0.0, cur_height, 0.0);
        renderWindow->Render();
    }

    void importMultipleModels() {
        QStringList objPaths = QFileDialog::getOpenFileNames(
            this,
            "Select One or More .OBJ Models",
            lastDir,
            "Wavefront OBJ (*.obj)"
            );
        if (objPaths.isEmpty()) return;

        lastDir = QFileInfo(objPaths.first()).absolutePath();

        QStringList failed;
        for (const QString &objPath : objPaths) {
            QFileInfo objInfo(objPath);
            QString expectedPngPath = objInfo.absolutePath() + "/" + objInfo.completeBaseName() + ".png";

            // addModelObject falls back to a solid color if the PNG does not exist
            if (!addModelObject(objPath, expectedPngPath)) failed << objInfo.fileName();
        }

        renderer->ResetCamera();
        renderWindow->Render();

        if (!failed.isEmpty()) {
            QMessageBox::warning(this, "Import failed",
                                 "No geometry could be read from:\n" + failed.join("\n"));
        }
    }

    bool addModelObject(const QString &objPath, const QString &pngPath) {
        QFileInfo objInfo(objPath);

        SceneObject obj;
        obj.fileName = objInfo.fileName();

        obj.objReader = vtkSmartPointer<vtkOBJReader>::New();
        obj.objReader->SetFileName(objPath.toUtf8().constData());
        obj.objReader->Update();
        if (obj.objReader->GetOutput()->GetNumberOfCells() == 0) return false;

        obj.clipper = vtkSmartPointer<vtkClipPolyData>::New();
        obj.clipper->SetInputConnection(obj.objReader->GetOutputPort());
        obj.clipper->SetClipFunction(plane);
        obj.clipper->Update();

        obj.mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
        obj.mapper->SetInputConnection(obj.clipper->GetOutputPort());
        obj.mapper->ScalarVisibilityOff(); // Ensures solid actor color is never overridden

        obj.actor = vtkSmartPointer<vtkActor>::New();
        obj.actor->SetMapper(obj.mapper);

        // a texture needs both the PNG file and UV coordinates in the OBJ
        const bool hasUVs = obj.objReader->GetOutput()->GetPointData()->GetTCoords() != nullptr;
        if (hasUVs && QFileInfo::exists(pngPath)) {
            obj.pngReader = vtkSmartPointer<vtkPNGReader>::New();
            obj.pngReader->SetFileName(pngPath.toUtf8().constData());

            obj.texture = vtkSmartPointer<vtkTexture>::New();
            obj.texture->SetInputConnection(obj.pngReader->GetOutputPort());
            obj.actor->SetTexture(obj.texture);
            obj.isTextured = true;
        } else {
            obj.color = partColor(nextColorIndex++);
            applyPartColor(obj.actor, obj.color);
        }

        renderer->AddActor(obj.actor);
        sceneObjects.push_back(obj);

        size_t objIndex = sceneObjects.size() - 1;
        createObjectControlCard(objIndex);
        emptyHint->setVisible(false);
        return true;
    }

    // các thẻ của imported model, ẩn hiện model, tuỳ chọn clip
    void createObjectControlCard(size_t index) {
        auto *card = new QFrame(objectListContainer);
        card->setObjectName("card");
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(10, 8, 10, 8);
        cardLayout->setSpacing(6);

        const SceneObject &info = sceneObjects[index];

        auto *titleRow = new QHBoxLayout();
        auto *swatch = new QPushButton(card);
        swatch->setFixedSize(20, 20);
        if (info.isTextured) {
            swatch->setText("T");
            swatch->setEnabled(false);
            swatch->setStyleSheet("padding: 0;");
            swatch->setToolTip("Textured model");
        } else {
            setSwatchColor(swatch, info.color);
            swatch->setToolTip("Click to change this part's color");
        }
        auto *nameLabel = new QLabel(info.fileName, card);
        nameLabel->setTextFormat(Qt::PlainText);
        nameLabel->setStyleSheet("font-weight: bold;");
        nameLabel->setToolTip(info.fileName);
        nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        titleRow->addWidget(swatch);
        titleRow->addWidget(nameLabel, 1);


        auto *clipCheck = new QCheckBox("Clip this part", card);
        clipCheck->setChecked(true);
        clipChecks.push_back(clipCheck);
        updateSelectAll();

        connect(swatch, &QPushButton::clicked, this, [this, index, swatch]() {
            if (index >= sceneObjects.size()) return;
            SceneObject &obj = sceneObjects[index];
            const QColor picked = QColorDialog::getColor(obj.color, this, "Part color");
            if (!picked.isValid()) return;
            obj.color = picked;
            applyPartColor(obj.actor, picked);
            setSwatchColor(swatch, picked);
            renderWindow->Render();
        });

        auto *unclippedRow = new QHBoxLayout();
        auto *unclippedLabel = new QLabel("When unclipped:", card);
        auto *showRadio = new QRadioButton("Show", card);
        auto *hideRadio = new QRadioButton("Hide", card);
        showRadio->setChecked(true);
        showRadio->setEnabled(false);
        hideRadio->setEnabled(false);

        auto *radioGroup = new QButtonGroup(card);
        radioGroup->addButton(showRadio);
        radioGroup->addButton(hideRadio);

        unclippedRow->addWidget(unclippedLabel);
        unclippedRow->addWidget(showRadio);
        unclippedRow->addWidget(hideRadio);

        unclippedRow->addStretch();

        cardLayout->addLayout(titleRow);
        cardLayout->addWidget(clipCheck);
        cardLayout->addLayout(unclippedRow);
        objectListLayout->addWidget(card);

        // nếu clipCheck is clicked -> update lại list clipChecks, render lại
        connect(clipCheck, &QCheckBox::toggled, this, [this, index, showRadio, hideRadio](bool checked) {
            if (index >= sceneObjects.size()) return;
            SceneObject &obj = sceneObjects[index];
            obj.isClipped = checked;
            updateSelectAll();

            showRadio->setEnabled(!checked);
            hideRadio->setEnabled(!checked);

            if (checked) {
                obj.mapper->SetInputConnection(obj.clipper->GetOutputPort());
                obj.actor->SetVisibility(true);
            } else {
                obj.mapper->SetInputConnection(obj.objReader->GetOutputPort());
                obj.actor->SetVisibility(obj.showWhenUnclipped);
            }
            renderWindow->Render();
        });

        connect(showRadio, &QRadioButton::toggled, this, [this, index](bool showChecked) {
            if (index >= sceneObjects.size()) return;
            SceneObject &obj = sceneObjects[index];
            obj.showWhenUnclipped = showChecked;
            if (!obj.isClipped) {
                obj.actor->SetVisibility(showChecked);
                renderWindow->Render();
            }
        });
    }

    // đọc tín hiệu từ cảm biến
    void updateFromSerial() {
        if (!serial.isDeviceOpen()) return;

        if (serial.available() > 0) {
            char raw_data[64];
            int serial_response = serial.readString(raw_data, '\n', 63, 5);

            if (serial_response > 0) {
                if (strcmp(raw_data, "0x0000") == 0) {
                    setStatus("MPU failed to start", "#e15759");
                } else if (strcmp(raw_data, "0x0001") == 0) {
                    setStatus("ToF failed to start", "#e15759");
                } else {
                    TransRot transrot;
                    if (String_To_TransRot(raw_data, transrot)) {
                        float tilt_cos = std::cos(transrot.pitch) * std::cos(transrot.roll);
                        tilt_cos = (tilt_cos > 0.01f) ? tilt_cos : 0.01f;

                        if (filter_height == -1000.00f) {
                            filter_height = (transrot.tof+20) * tilt_cos;
                        } else {
                            filter_height += 0.1f * ((transrot.tof+20) * tilt_cos - filter_height);
                        }
                        raw_filtered_height = filter_height * tofSensitivity;
                        cur_height = raw_filtered_height + offset;
                        cur_roll = transrot.roll;
                        cur_pitch = transrot.pitch;
                        cur_yaw = transrot.yaw;

                        double o[3];
                        o[0] = std::sin(cur_pitch);
                        o[1] = -1*std::cos(cur_roll)*std::cos(cur_pitch);
                        o[2] = std::sin(cur_roll)*std::cos(cur_pitch);

                        plane->SetNormal(o[0],o[1],o[2]);
                        plane->SetOrigin(0.0,cur_height,0.0);
                        renderWindow->Render();
                    }
                }
            }
        }
    }

    QVTKOpenGLNativeWidget *vtkWidget = nullptr;
    QComboBox *portCombo = nullptr;
    QPushButton *connectBtn = nullptr;
    QLabel *statusLabel = nullptr;
    QLabel *emptyHint = nullptr;
    int nextColorIndex = 0;
    QCheckBox *selectAllCheck = nullptr;
    std::vector<QCheckBox*> clipChecks;

    QSlider *offsetSlider = nullptr;
    QDoubleSpinBox *offsetSpin = nullptr;

    QWidget *objectListContainer = nullptr;
    QVBoxLayout *objectListLayout = nullptr;
    QString lastDir = QDir::homePath();

    vtkSmartPointer<vtkGenericOpenGLRenderWindow> renderWindow;
    vtkSmartPointer<vtkRenderer> renderer;
    vtkSmartPointer<vtkPlane> plane;
    vtkSmartPointer<vtkOrientationMarkerWidget> axesWidget;

    std::vector<SceneObject> sceneObjects;

    serialib serial;
    float filter_height = -1000.00f;
    float raw_filtered_height = 0.0f;
    float offset = -2.0f;
    float tofSensitivity = 0.02f;
    float cur_height = -2.0f, cur_roll = 0.0f, cur_pitch = 0.0f, cur_yaw = 0.0f;
};

static void applyTheme(QApplication &app) {
    app.setStyle(QStyleFactory::create("Fusion"));

    QPalette p;
    p.setColor(QPalette::Window, QColor("#1f2229"));
    p.setColor(QPalette::WindowText, QColor("#e6e8ee"));
    p.setColor(QPalette::Base, QColor("#171a20"));
    p.setColor(QPalette::AlternateBase, QColor("#262a33"));
    p.setColor(QPalette::Text, QColor("#e6e8ee"));
    p.setColor(QPalette::Button, QColor("#2e333e"));
    p.setColor(QPalette::ButtonText, QColor("#e6e8ee"));
    p.setColor(QPalette::Highlight, QColor("#3d7eff"));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, QColor("#2e333e"));
    p.setColor(QPalette::ToolTipText, QColor("#e6e8ee"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#6b7280"));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor("#6b7280"));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#6b7280"));
    app.setPalette(p);

    app.setStyleSheet(R"(
        QGroupBox {
            border: 1px solid #353b47; border-radius: 8px;
            margin-top: 10px; padding: 14px 8px 8px 8px; font-weight: bold;
        }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #8fb4ff; }
        QPushButton {
            background: #2e333e; border: 1px solid #414857;
            border-radius: 6px; padding: 6px 12px;
        }
        QPushButton:hover { background: #3a4150; }
        QPushButton:pressed { background: #262a33; }
        QPushButton#primary { background: #2f6fe4; border-color: #2f6fe4; color: white; font-weight: bold; }
        QPushButton#primary:hover { background: #4482f0; }
        QPushButton#primary:pressed { background: #265ec4; }
        QFrame#card { background: #272b35; border: 1px solid #353b47; border-radius: 8px; }
        QSlider::groove:horizontal { height: 6px; background: #353b47; border-radius: 3px; }
        QSlider::handle:horizontal {
            width: 16px; margin: -5px 0; border-radius: 8px; background: #5b93ff;
        }
    )");
}

int main(int argc, char *argv[]) {
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());

    QApplication app(argc, argv);
    applyTheme(app);
    SlicerMainWindow window;
    window.show();
    return app.exec();
}